# Tibia 7.72 on the Tecra (13 Dec 2026)

The client in `C:\Program Files\Tibia` has `Engine = 1` for OpenGL in `Tibia.cfg`. It was previously `Engine = 0`. Change the file while the game is closed.

## Why the client rejected OpenGL

The ICD log shows successful creation of a window context, followed by `DrvGetProcAddress(wglGetExtensionsStringARB) = 00000000`. The client checks `WGL_ARB_pbuffer` and `WGL_ARB_pixel_format` both during engine detection and initialization. It requires a single-buffer format with at least 24 RGB bits and 8 alpha bits, with OpenGL supported by the ICD. The RGB565 desktop format does not meet these requirements.

## First launch

`gl/pbuffer.c` provides WGL extension queries, format selection and queries, and an offscreen buffer. A hidden window with its own DC allows the client to go through the system opengl32.dll. Mesa creates the actual RGBA8 buffer without Z in RAM. `gl/swctx.c` skips presentation and hardware rendering for it. The window context can still use the chip. `WGL_FULL_ACCELERATION_ARB` here means ICD support. Rasterization to RGBA8 is software-based.

A test on a 16 bpp desktop with `Engine = 1` and default rendering options confirmed two successful `DrvShareLists` calls (probe and startup), a 640×480 buffer, a 600×450 window, and repeated context switches after the menu appeared. The first switch from the buffer to the window took about 50 s. In a later sample, subsequent returns to the window were about 0.61 s apart. This is the time between `DrvSetContext` entries; FPS in the game was not measured. Login and gameplay were not tested.

## Menu performance

The first ICD profile showed an average of 632 ms per frame (149 frames, about 1.58 FPS). The pbuffer accounted for about 580 ms of the time between context switches. Tibia stores the image in a 1024×512 RGBA8 texture. It plays it back into a 640×480 buffer, draws additional pieces, then calls `glCopyTexSubImage2D`. It does this about 300 times during startup alone.

- `gl/swctx.c` intercepts 1:1 rectangles in TNL with white vertex color and an ARGB8888 texture. For integer coordinates, samples land at texel centers even with GL_LINEAR. The code clips writes to the buffer, accounts for the GREATER 0 alpha test, and swaps the R/B channels. Other states go through swrast.
- `gl/hwtex.c` copies RGBA8 directly into the texture without an intermediate image. If nothing changed, it skips reloading the level to the card.
- After a full copy from the start of the buffer to the start of level 0, the driver remembers one buffer–texture pair. As long as their pixels match, it can skip replaying the 1:1 draw with the same coordinates and the next full copy. A write to the texture, a changed buffer pixel, a swrast write, or exposing a pixel pointer invalidates this information. This assumes one drawing thread, as with the texture LRU.

The result on the Tecra for a 600×450 window at 16 bpp with the limit set to maximum is **21.67 FPS**, according to the counter in Options → Graphics → Advanced with OpenGL selected. In a profile of the whole menu transition, 228 frames took an average of 46.55 ms per frame. Of 69,633 rectangles, 223 identical-image replays were skipped. Startup took about 10 s. Logs and screenshot are local in `work/tibia/` (`closed.log`, `test5.log`, `d.bmp`). The result covers the menu, without logging in.

`GLBENCH.EXE C:\TRIDTEST\GLPB.TXT w` passed on the Tecra (exit code 0). It checks pbuffer creation, channels and alpha test, clipping to buffer dimensions, texture change after copy, buffer clear, and reading the shared texture from a window context.

## Tibia 7.6 on the desktop, DirectDraw (21 Dec 2026)

The client in `TIBIA\Tibia76\tibia76` uses DirectDraw. On a 1024×768×16
desktop with the frame limit at 201, the menu shrinks a 640×480 background
to 600×450. The HAL trace showed about 221 ms between the second surface
Lock and the first Unlock. Both locks disappeared at 640×480.

| Window | Before | After | Final sample |
| --- | ---: | ---: | ---: |
| 600×450 | 4.33 FPS | 40.65 FPS | 244 / 6.003 s |
| 640×480 | 66.50 FPS | 66.08 FPS | 397 / 6.008 s |

Estimates use GetBltStatus counts (one per menu cycle with 476 SetColorKey
calls). Both screenshots matched their respective baselines byte for byte.
No login or gameplay test. Local samples in `work/t76` (base, s640, final, final640).

In new mode with blt=1, `hal/newhal.c` wraps DirectDraw's emulated Blt
(HEL) at CreateSurface. It routes unclipped SRCCOPY with WAIT between
distinct local 16-bit surfaces to the HAL under Win16Mutex for a 16:15
reduction on both axes up to 450,000 output pixels. Advertising BLTSTRETCH
caused E_NOTIMPL for other ratios. Preserving the original caps and passing
other operations to HEL restored 599×449.

Sample x comes from x + floor((x + 7) / 15), likewise for y. This gives
41 × 31 unscaled copies for the background. With a single windowed D3D
context in the calling process, the driver batches copies via field +0x284
as in E1, restoring it after each operation and using normal synchronization
for the last copy. Trial builds reached 24.2 FPS without batching and
49.7 FPS with global e1=1. E1 remains off by default (docs/06).
DDTEST 12 and 13 checked pixels, margins and HEL with a source key.
Both passed.

## DirectDraw scaling at arbitrary aspect ratios (21 Dec 2026)

After v0.1.3 the HAL accelerates enlargement, reduction and mixed axes
for all applications. The 16-bit SRCCOPY conditions above still apply,
with the ratio and pixel count limits removed. Color keys, clipping
and scaling within a single surface still use emulation.

For a small number of rectangles the 2D engine copies each directly to
its final position. Otherwise it scales columns first. It expands rows
from the bottom up or compacts each band toward the top, using only
the destination rectangle as temporary storage. DDTEST 14–25 compare
the output and margins against HEL using a color key absent from the
pattern to force emulation. All cases matched.

Tibia 7.6 menu on a 1024×768×16 desktop, approximately 2.8 seconds per
size using GetBltStatus counts. All eight screenshots matched their
baselines. No login. Local samples in `work/t76` (pre, wide3).

| Window | FPS v0.1.3 | FPS after |
| --- | ---: | ---: |
| 708×502 | 3.56 | 46.05 |
| 800×600 | 3.91 | 35.71 |
| 987×703 | 3.57 | 24.56 |
| 831×450 | 3.92 | 32.58 |
| 600×570 | 3.56 | 50.36 |
| 600×450 | 40.55 | 52.07 |
| 640×480 | 65.62 | 65.93 |
| 1012×737 | 3.55 | 23.38 |
