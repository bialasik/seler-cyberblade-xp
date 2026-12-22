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

## Tibia 7.6 in game: D3D context and the queue (22 Dec 2026)

**Launching.** `tools/tecra/tibia/t76run.sh` drives `T76GO.EXE` (`tools/tecra/bench/t76go.c`)
on the Tecra. `start NAME` does the following:
1. starts the YurOTS server if it is not running and waits for port 7171;
2. starts the client and writes 192.168.1.82 into its memory (the four login server entries
   at 0x5EFBC0) instead of using the IP changer;
3. logs in with account 111111/tibia, picks the first character and takes menu and game
   screenshots.

Other commands:
- `measure NAME [S]` reads FPS from the client's own counter (a double at 0x5F6DE8) plus
  the HAL counters, broken down by `t76stats.py`;
- `menu NAME [S]` does the same in the menu without logging in;
- `stop` closes the client and clicks Exit in the Warning dialog;
- `stopserver` closes the client and the server.

The tool checks the client's code bytes before patching memory. Results go to
`work/results/t76/`.

**Diagnosis.** In game, Tibia creates one windowed D3D context (lighting, one
`DrawPrimitives2` per frame), and with a context every Blt went to the original. In a window
the original closes its list after each Blt and waits for the chip to go idle. A frame has
about 1400 keyed 32×32 sprites, each preceded by SetColorKey. It also has one 480×352 →
788×577 stretch, a 1020×717 copy to the screen with `IsClipped` (one rectangle) and two Locks.

**Changes in `hal/newhal.c`** (maximized 1020×717 window, 1024×768×16 desktop):

| Step | Game (FPS) | Menu (FPS) |
| --- | ---: | ---: |
| baseline HAL (commit 6baf89a) | 15.75 | 22.97 |
| field +0x284 = 1 only during off-screen Blts | 19.62 | |
| win2d: Blt through MMIO and the queue with a windowed context | 25.95 | |
| Unlock without waiting for our operations | 26.30 | |
| clipped Blt and GetBltStatus in our code | 26.41 | 30.23 |

- **win2d** (`[new] win2d=1`, the default, read at the first context). Conditions: exactly
  one D3D context, windowed and in the calling process, the `queue` group enabled and the
  original's list ring empty. Then Blt goes through MMIO and the video-memory queue as it does
  without D3D. Each copy and fill is followed by two 1×1 repeats, as the original does with
  D3D. Every original callback first finishes our operations and disables the queue
  (`orig_handoff`). If the original's ring is not empty, the original does that Blt and drains
  its lists along the way. Certain from the code and tests; W2DTEST checks 2D → 3D ordering.
- **SetColorKey and Unlock** on ordinary surfaces go to the original without waiting. The code
  shows it only touches metadata there and never the chip (certain). Unlock fell from 617 µs to
  0.4 µs.
- **Blt with `IsClipped`.** The original ignores the clip fields and draws `rDest`. We draw each
  list rectangle clipped to `rDest` separately, unscaled. Multiple rectangles are handled only
  with `DDBLT_WAIT` and when the source is not the destination. Under win2d GetBltStatus
  answers itself when the original's ring is empty: 1.9 µs instead of 457 µs.

**Rejected: 1×1 repeats only when handing the chip to the original.** W2DTEST passed with no
differences, but the Tecra froze completely while Tibia started and needed a hard reset.
Probable cause: GDI draws through `.drv` without a HAL handoff, and `.drv` waits for an idle
pattern in 0x2800 that may never come without the repeats (needs checking, which means more
hangs). The repeats stay after every operation.

**Frame after the changes** (38 ms; `TRIDEV_T_BLT` events, `tecractl.py trace`):

| Stage | Time |
| --- | ---: |
| stretch 480×352 → 788×577, about 535 2D copies | 13.7 ms |
| copy to the screen, 1020×717 | about 4.8 ms |
| about 1400 sprites, about 8.4 µs of chip time per 32×32 copy (`ENGTEST` q) | about 11.8 ms |
| `DrawPrimitives2` (lighting) | 2.35 ms |

So the chip is busy about 32.6 ms of each 38 ms frame. The screen copy no longer waits, but the
wait moved to the queue limit: `g_q_cost` then reset only when the chip went idle, so after
about 10 ms of chip work the CPU waited for a full drain. `ENGTEST` p later found the queue
progress register (0x2F00 read while the queue runs, next section).

**Next step: stretching with the 3D engine (to be investigated).** The narrow columns cost the
most: about 309 copies 2–3 pixels wide by 352 rows. Texture slots have their own pitch
(0x2D80–0x2D94, `docs/08`), so the game surface (pitch 960) can serve as a 512×512 texture
without a copy. The stretch would then be one point-sampled quad. Tibia still calls a plain
DirectDraw Blt; the 3D engine runs only inside the callback. Open questions:
- whether the windowed original resends all of its state at the next `DrawPrimitives2`
  (according to the code it does while field +0x284 = 0: `docs/06`, E1; to be checked on the
  hardware);
- how to separate 2D and 3D work (the original uses the 1×1 repeats);
- whether sampling matches HEL.

**Test.** `W2DTEST.EXE result [frames]` reproduces Tibia's pattern:
- a D3D context on a 480×352 surface, keyed sprites and D3D scenes in the middle of the series;
- a stretch and a copy to a window partly covered by a small window (4 clip rectangles).

It compares the game surface, the stretch and the window with a CPU reference and checks that
the cover window is untouched. The final HAL showed 0 differences in 6 frames.

## Tibia 7.6: queue, cost model and the 2D stretch limit (22 Dec 2026, continued)

Maximized 1020×717 window, 16 bpp. FPS figures from different map spots do not compare: on the
same HAL two spots gave 34.1 and 30.6 FPS. The variants were therefore compared at one spot
(table below), switched in HAL.INI with only the client restarted.

**Queue progress** (`ENGTEST` p, certain for the test). 0x2F00 read while the queue runs
gives the queue fill in 16-byte units. It drops by about 3.5 per fill with seven writes and
reads 0 when idle. 0x2158 and 0x2138 return the values of the current operation. The chip
prefetches about 24 writes. Reads during work broke nothing. `q_room` therefore waits only
until the queue holds at most the limit minus the new operation's cost, not for full idle.
It derives the remaining work from the operation history and the fill (`q_remaining`). At the
first spot (in front of the temple) this gave 26.41 → 27.81 FPS, and the chip was busy 70.6%
of the time instead of 63.5% (`GPUBUSY`).

**The wait before the screen copy** (`QSTAT` event, certain). Right after the stretch the
queue holds 26 KB, about 9.2 ms of estimated work. After GetBltStatus there is a 7.9 ms gap
with no HAL call at all. On entry to the `IsClipped` Blt the queue is already empty and
0x2800 = 0x84AA8AFF, the `.drv` idle pattern. So something outside the HAL waits for the
whole chip before every Blt to the screen. Probably DirectDraw calls `deBeginAccess` in the
`.drv` (1008:8A1A, `docs/03`), which waits for idle. The cursor position does not matter: the
cursor in the window gave 27.87 FPS, outside it 27.56. As a result all chip work before the
screen copy, including the whole stretch, is on the frame's critical path. A frame is about
16–19 ms of CPU work up to `DrawPrimitives2`, then `DrawPrimitives2` (2.6 ms, original), then
the stretch (about 13.5 ms of chip time) and about 100 sprites.

**Queue cost model** (`op_cost`, certain from measurements). The old model counted 2600 units
(about 6 µs) per operation, twice that with D3D, and nothing per row. A 32×32 sprite came out
at about 19 µs while the chip needs about 8–10 µs. A 2×352 column came out at 11–17 µs against
a real 30 µs. The 4 M limit therefore stopped the CPU at the sprites for about 3 ms per frame
before the chip had the work. The new model:

| Component | Units | Time |
| --- | ---: | ---: |
| copy, per pixel | 3 | |
| row | 30 | about 70 ns |
| operation | 600 | about 1.4 µs |
| 1×1 repeat with D3D | 450 | about 1 µs |

The model checked against SCLTEST: 2×352 column 32.6 µs (measured 30.5), 1020×717 copy
5.1 ms (4.8), 64×11 block 7.0 µs (5.3). The limit is 6 M, about 14 ms of chip work. The
smallest operation cost is the limit / 1250, so the 256 KB ring never holds more than about
130 KB of writes. The `.drv` reserves the ring; we take no new memory. HAL.INI `[new]`, read
at DriverInit and at the first D3D context:
- `qmax=` the limit in thousands of units, default 6000;
- `qold=1` the old model, for comparisons; its limit is capped at 6000.

**Queue state without reading 0x2C04.** `q_on()` read the register on every Blt. The HAL now
remembers the state and forgets it:
- whenever the chip goes to the original or to the ICD;
- after the queue is turned off;
- at DriverInit;
- after 4 ms at the latest.

Sprite in the HAL: median 2.32 → 2.10 µs. A register read thus costs about 0.2 µs, not 0.8 µs
like a video memory read. Gain about 0.3 ms per frame.

**Comparison at one spot** (15 s, cursor in the window):

| Setting | FPS | Blt avg |
| --- | ---: | ---: |
| `qold=1 qmax=4000` (as before these changes) | 28.26 | 8.7 µs |
| `qold=0 qmax=4000` | 29.50 | 7.4 µs |
| `qold=1 qmax=6000` | 30.03 | 2.9 µs |
| `qold=0 qmax=6000` (default) | 30.92 | 2.9 µs |
| `qold=0 qmax=8000` | 31.02 | 2.2 µs |
| `qold=0 qmax=12000` | 31.07 | 2.2 µs |

Above 6000 the gain is within noise, and a longer queue lengthens the worst Lock and GDI wait,
so 6000 stays the default. Checks on the final HAL, 0 bad pixels everywhere:
- W2DTEST: 6 frames, 0 differences;
- DDTEST: all tests;
- GDISTRES with D3DBENCH windowed (`ws`, 38 s, 95k GDI pixels);
- GDISTRES with FLIPTEST.

**The 2D engine's stretch limit** (SCLTEST, ENGTEST s; certain for the measurements). Data:
- The 480×352 → 788×577 stretch takes 13.3 ms without D3D: X axis 10.0 ms, Y axis 3.2 ms.
  With a D3D context it takes 13.65 ms because of the 1×1 repeats.
- Columns of 1, 2, 3 and 8 pixels by 352 rows: 29.0, 30.0, 33.6 and 44.7 µs. A 788×577
  copy: 3.04 ms (6.7 ns per pixel).
- A narrow 2×128 copy costs 73–87 ns per row at a 64–512 B pitch, 107 ns at 1024 B and
  147 ns at 2048 B.
- Each 2D copy has one source-to-destination offset. The 480 → 788 X axis has 309 distinct
  offsets, so it needs about 309 × 352 ≈ 109k operation rows of at least about 70 ns each.
  That is a minimum of about 7.6 ms. The Y axis is about 3 ms of pixel copying.

The periodic layout (788/480 = 197/120) was checked and rejected. Source seen with a 240 B
pitch, intermediate buffer with a 400 B pitch:
- A 2×352 column takes 27.6 µs instead of 30.0 µs.
- The Y axis would need 4 times as many operations (904 instead of 226).
- The balance is about zero, plus a permanent buffer of about 560 KB.

`STRETCHDIBITS` in the `.drv` stretches on the CPU. There is no 2D hardware stretch command
(section "Hardware stretch in the 2D engine" below). The 2D engine stretch (13.3 ms) is close to the chip's limit. Only a textured quad in
the 3D engine inside the DirectDraw Blt could cut it substantially, an estimated 3–5 ms (to be
investigated, previous section).

**Tools.**
- `SCLTEST.EXE result [d]`: cost of the stretch and its parts through DirectDraw Blt, without
  D3D and with a context.
- `GPUBUSY.EXE result [s]`: chip busy time, list transfer and queue fill, sampled every 1 ms.
- `ENGTEST` s: narrow copies versus pitch.
- `ENGTEST` p: reads of 0x2F00–0x2F3C, 0x2138 and 0x2158 while the queue runs.
- `T76GO` step `mouse X Y` (cursor to a screen point); the `fps` step reports the cursor
  position.
- `t76run.sh`: the `T76PRE` variable with steps before the measurement.
- The `TRIDEV_T_QSTAT` event (type 9: queue state after GetBltStatus, before a clipped Blt and
  after a stretch; `tecractl.py trace`).

## Hardware stretch in the 2D engine: it does not exist (22 Dec 2026)

I looked for a stretch command in the 2D engine, because Tibia's stretch through 2D copies takes
13.3 ms. Result: the XP 2D engine cannot stretch (certain for the operation codes, probable for
the 2D block as a whole).

**Driver code.** Checked every write to 0x2100–0x21FF in the Toshiba 6046 HAL and `.drv`, the
Trident 6077 HAL, `.drv` and ICD, and the XP4 HAL (certain):
- The operation codes (byte 0 of 0x2124) are only 1 (copy), 2 (fill), 3 (horizontal span,
  length in 0x2142) and 4 (Bresenham line, pattern in 0x2144).
- There is always a single size (0x2140). No driver reports or performs a 2D stretch. `STRETCHBLT`
  and `STRETCHDIBITS` in `.drv` stretch on the CPU.
- `.drv` does have hardware clipping: 0x2148 and 0x214C are the rectangle corners (X<<16 | Y,
  bottom-right inclusive), enabled by bit 30 of 0x2128 (from the `BITBLT` code; not tested
  outside the rectangle).

**Public sources.**
- X.org (`trident_regs.h`, `xp_accel.c`): TGUI codes 0–9, i.e. copy, ROP4 copy, span, line,
  short vector, fast line, trapezoid and ellipses. No stretch. For XP it uses only copy and line.
- CyberBlade i1 datasheet (VT8601A): the 2D engine does BitBLT, image and text transfer, lines,
  short vectors, fills and clipping. Only video is scaled: the overlay at display time (CR80–CR83)
  and shrinking on capture. Neither writes an enlarged image to memory.
- VBIOS 1.60 does not use the 2D engine. It only has panel scaling at display time (GR52/GR53).

**Tests on the Tecra** (`OPPROBE.EXE`, results in `work/results/t76/opprobe-*.txt`):
- The 2D register file is 16 words, 0x2120–0x215F. The rest of 0x2100–0x21FF mirrors them
  (`MMIOSCAN` read). There is no room for a separate source size.
- All 256 values of the operation byte, on a clipped copy: the decoder knows only five
  operations. Bits 0–2 equal to 0 give no operation, 2 a ROP4 copy, 3 a span, 4 a line (these
  three only with bit 3 clear). Every other value acts as a plain copy. None hung the chip.
- Bits 3, 4, 7, 11, 17–21, 23, 24, 28 and 29 of 0x2128 and bits 18–23 of the command word do not
  change the copy. With bit 27 or 31 of 0x2128 nothing appears in the destination (where the
  pixels go is to be checked; possibly another memory).

**Conclusion.** The only block of the chip that enlarges an image in memory is the 3D engine
(texturing). A faster stretch can therefore only come from a textured rectangle drawn by the HAL
inside an ordinary DirectDraw Blt. Tibia keeps using DirectDraw.

## Stretching with the 3D engine inside Blt (`scale3d`, 22 Dec 2026)

Tibia still calls an ordinary DirectDraw Blt. With `[new] scale3d=1`, the HAL draws an unkeyed
stretch as one textured triangle on the 3D engine instead of hundreds of 2D copies. The option
is off by default (the "3D engine stretch" checkbox on the "3D Driver" tab, `docs/29`). The HAL
reads it at DriverInit and at the first D3D context, like `qmax`, so a change takes effect at
the next game start without restarting Windows.

**How it works** (`scale3d()` in `hal/newhal.c`, registers from `docs/08`):
- The texture is the source surface itself: slot 0 with its address and pitch, no copy. The
  texture size is the nearest power of two ≥ the right and bottom edges of the source (up to
  2048). Point sampling, colour and alpha from the texture, no Z, blending, fog or dithering.
- Destination pixel centres are at integer coordinates, as in D3D. A test with a 0.5 offset
  got half the image wrong (certain, `TEXSCALE` variant d).
- Texture coordinates give the same samples as HEL and our 2D path:
  `sample = (p·src + bias) / dst`. U and V get an offset in the middle of the range that
  keeps every sample: `(dst − rmax − rmin) / 2`, where rmin and rmax are the extreme residues
  of `(p·src + bias) mod dst`.
- An ordinary rectangle made of two triangles got two of Tibia's columns wrong (98 and 295 at
  480 → 788), only in the triangle whose left edge is the diagonal. The chip computes u at the
  start of each span along the left edge, and along a slanted edge it is off by about
  2–4/788 texel. Fix: one triangle (xa, ya), (xa+2w, ya), (xa, ya+2h) with a vertical left edge
  and a horizontal top edge, clipped to the destination rectangle by the chip's scissor
  (0x2C80/0x2C84). The image then matches pixel for pixel (certain for the sizes in these
  tests).
- Before drawing: the queue is empty, and the lists and both engines are idle. Drawing is
  synchronous: after the triangle we wait for idle (0x2800 bits 31 and 0). 0x2C00 and 0x2C04
  (with the queue bit) are readable and go back to their previous values. The other 3D
  registers are write-only. Restoring them is left to the windowed D3D context (field +0x284 =
  0): the original then resends its whole state at BeginScene and `DrawPrimitives2`. W2DTEST
  confirms this: the D3D quads drawn after the stretch are correct.
- The path runs only with no D3D context, or with one windowed context of the current
  process (win2d), with no ICD context open (the ICD does not restore its state), in 16 bpp
  RGB565, and for surfaces outside a Flip chain. All other cases still go through 2D.

**Measured with `TEXSCALE.EXE`** (`tools/tecra/bench/texscale.c`, results in
`work/results/t76/texscale-*.txt`; 480×352 → 788×577, compared with a HEL image computed on
the CPU):

| Variant | Time | Wrong pixels |
| --- | ---: | ---: |
| two-triangle rectangle, centred offset | 2.61–2.67 ms | 1154 (columns 98, 295) |
| one triangle with scissor, centred offset | 2.57–2.67 ms | 0 |
| one triangle, X only (788×352) | 1.63 ms | 0 |
| 2D stretch (for comparison, SCLTEST) | 13.3–13.65 ms | 0 |

The chip fills about 171 Mpix/s.

**Results** (Tecra, 16 bpp, HAL with `scale3d`):
- W2DTEST (Tibia's pattern with an image check): frame 61.3 → 49.5 ms, 0 differences in the
  game surface, the stretch and the window, also over 356 frames under GDISTRES.
- DDTEST: 19 stretch sizes (enlarging, shrinking, size 1, keyed and unkeyed) match HEL pixel
  for pixel. Unkeyed cases stretched on both axes 0.7–1.8 ms → 0.19–0.37 ms. Stretching on one
  axis only gains nothing (e.g. 175×111 → 175×220 323 → 336 µs); keyed stretches are unchanged
  (the 3D path does not engage).
- Tibia 7.6 in game, maximised window, same character position, 15 s:

| `scale3d` | Mean FPS | min–max |
| --- | ---: | --- |
| 0 | 30.76 | 30.24–30.91 |
| 1 | 47.87 | 46.97–48.23 |

**GDI during the test.** The user noticed that the GDISTRES window updates more slowly while
W2DTEST runs. GDISTRES with W2DTEST for 40 frames, alternating: 66.8 and 66.2 GDI operations
per second with `scale3d=0`, 60.2 and 63.8 with `scale3d=1` (the first, longer comparison: 84
and 65). Cause to be checked. The synchronous wait for the triangle (about 2.7 ms per W2DTEST
frame out of about 660 ms) does not explain it. The `.drv` waits for the whole chip to go idle
with no timeout (1000:4B9B), so a lasting change in 0x2800 would hang GDI. That does not
happen.

**Context leak after a killed process (fixed).** A process that is killed or hangs
(TerminateProcess, e.g. by GDISTRES at its time limit) never calls ContextDestroy. Win98
cleans up after it with the DestroyDDLocal callback; there the original frees only the surface
handle table and does not destroy the contexts (docs/09, "Quake 3 too dark").
Our `g_contexts` counter stayed too high until Windows restarted. Every later
windowed D3D program, Tibia included, then went through the original without win2d or
`scale3d` (W2DTEST 106 ms per frame instead of 50–56 ms). Now the HAL records the DirectDraw
object (`lpDDLcl`) of each context, and at DestroyDDLocal for that object it removes its
undestroyed contexts from the counter. If they were the last ones and the list ring is empty,
the original goes back to MMIO, as after ContextDestroy. Checked: W2DTEST killed after 20 s (7
contexts created, 6 destroyed), the next run 50–52 ms per frame.
