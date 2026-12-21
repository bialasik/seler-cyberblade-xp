# DirectDraw acceleration on the CyberBlade XP 9910

21 December 2026. See the [Polish implementation plan and measurements](../docs-pl/39-directdraw.md).
The baseline is v0.1.4. The first priority was avoiding CPU reads from
video memory. The second was reducing waits on the 2D engine.

## Scope

* In new mode with blt enabled, local surfaces matching the display can
  use indexed 8-bit, RGB16 or RGB32 operations. Command format bytes 0,
  1 and 2 were verified on the Tecra. The original HAL retains ownership
  of command lists while a D3D context exists. The display driver and
  OpenGL ICD are unchanged.
* CreateSurface adds seven video-to-video raster operations to dwRops
  after the display driver has populated the caps. An earlier GetCaps
  query may still report the old set. DDACCEL checks SRCAND, SRCPAINT,
  SRCINVERT, NOTSRCCOPY, MERGEPAINT, SRCERASE and NOTSRCERASE against CPU
  results. SetColorKey on ordinary 2D blits can proceed while earlier
  commands with their own keys are still running.
* Scaled copies can now use disjoint rectangles in one surface. During
  a batch under Win16Mutex, the HAL reuses the established source, target,
  raster operation and key until the source changes or the queue reaches
  its work limit. The state is local to one Blt.
* With source transparency the original destination must survive. Small
  batches copy directly. Above 2048 estimated rectangles with both axes
  changing, the HAL tries a local DirectDraw allocation. It scales columns
  into this buffer without a key, then rows onto the destination with the
  key. The 32×32 to 128×128 case takes 194 copies instead of 9409. The
  driver waits before releasing the allocation. On an engine timeout it
  retains the block until heap recreation to prevent premature reuse.
  Where scratch space is unavailable, the estimated command count and
  number of distinct samples determine whether direct copies are worthwhile.

## Verification

Run DDACCEL.EXE on Windows 98 SE to exercise 640×480 at all three depths.
It restores the desktop between modes. The 128×96 to 120×90 source-key
test took 79, 117 and 197 µs at 8, 16 and 32 bpp, down from 9859, 9743
and 9900 µs. Timings include the final Lock. The runtime still rejects
scaled destination keys with DDERR_NOSTRETCHHW, reported as a skip.
Unscaled destination keys passed.

DDTEST compares local surfaces with and without WAIT. At 16 bpp a keyed
160×160 to 192×192 copy took 697 µs versus 21409 µs with emulation.
Free VRAM stayed at 14,431,232 bytes over 256 scratch allocations.
FLIPTEST passed. GDISTRES checked 91,152 pixels alongside D3DBENCH.
All 20 windowed scenes matched their back buffers.

Clipped scaling, overlapping source and destination, key ranges, format
conversion and non-WAIT scaling still rely on existing paths. Further
work includes preserving sample phase across clipping rectangles,
profiling RAM and AGP traffic and assessing textured rectangles for
large stretches. No 24-bit measurements were taken.

The Tibia 7.6 menu ran at 45.84 FPS at 708×502 compared with 46.05 in
v0.1.4. All eight window sizes matched the [reference images](11-tibia.md).
No login or gameplay test was performed.
