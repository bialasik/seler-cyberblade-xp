# OpenGL in 32 bpp

23 Dec 2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL `new` · `GLBENCH B`, `PIPETEST` · [Polish version](../docs-pl/42-opengl-32bpp.md)

**Status.** The ICD now renders on the chip in 32 bpp desktops and modes too, windowed and fullscreen with Flip. Such windows used to be drawn entirely by the CPU: the `GLBENCH` `q3` scene (640×480) took 1.23 s per frame and now takes 8.6 ms. 32 bpp is slower than 16 bpp and no driver will change that: card memory bandwidth is the limit, and color and Z take twice as many bytes. The 24+8 Z buffer costs more than the color itself.

Quake 3 Arena Demo 1.11, `demo001`, fullscreen, default ICD settings:

| Color and Z | 640×480 | 1024×768 |
| --- | ---: | ---: |
| 16 bpp, Z16 | 61.7 | 29.7 |
| 32 bpp, Z24S8 (what Quake 3 gets when set to 32-bit) | 45.7 | 15.5 |
| 32 bpp, Z24S8, `zslice=8` | 47.9 | 16.5 |
| 32 bpp, Z16 (`z16=1` or the game setting) | 55.0 | 21.3 |

**Two options for speed**, both in the `[gl]` section of `C:\TRIDTEST\TRIDGL.INI`, both off by default because they reduce Z precision:

- `z16=1`: in 32 bpp, offer only formats with a 16-bit Z buffer. Largest gain. Z precision is the same as in 16 bpp modes, and a game that uses stencil (e.g. `r_shadows 2` shadows) will not get it.
- `zslice=8`: really clear the Z buffer only every eighth frame (section 3). Stencil stays; 21 of the 24 Z bits remain. Values 2, 4, 8 and 16 cost 1, 2, 3 and 4 bits.

## 1. What the ICD does

**Pixel formats** (32 bpp desktop), in this order:

| Color | Z and stencil | Back buffer |
| --- | --- | --- |
| XRGB8888 | 24+8 | yes |
| XRGB8888 | 16 | yes |
| ARGB8888 | 24+8 | yes |
| ARGB8888 | 16 | yes |
| XRGB8888, ARGB8888 | 24+8 | no |

Formats without alpha come first because a target with alpha rules out some shortcuts (`sqclip`: a black texel with alpha 1 would change target alpha). With `z16=1` the list has the same colors but only Z16.

**Target, blending, masks.** The 0x2C54 target codes, the separate color and alpha fields in 0x2C3C, and the odd 0x2C94 masks on ARGB8888 are described in [08](08-3d-registers.md). Thanks to the separate fields the chip does `glBlendFuncSeparate` and target alpha itself, and an “RGB only” or “alpha only” mask is replaced by blending with the pair zero, one. Software rendering is needed in the same cases as in 16 bpp.

**Clear.** One 32-bit fill by the 2D engine with the word `Z << 8 | stencil` clears Z24S8, as the original driver's Direct3D Clear does. It always writes the whole word, so the ICD tracks the stencil value shared by the whole buffer. While it is known, clearing Z alone takes the same path. Once the program has changed stencil by drawing, Z alone or stencil alone is cleared with a 3D quad. The pixel format in the 2D command (0x2124 bits 8–15: 1 = 16 bpp, 2 = 32 bpp) belongs to the operation, not the screen mode, so texture copies through the staging buffer (`texstage`) work unchanged.

**Textures go to AGP first.** In 32 bpp, color and Z use up the whole card memory bus, while textures in AGP arrive by a different route. `agptex=1` therefore places new textures in AGP right away in 32 bpp; in 16 bpp it still does so only once the card is full. A texture changed after its first use is moved to the card, because only there can the change go as a copy in the list, without waiting for the chip.

| Quake 3 640×480, same earlier ICD build | textures on the card | textures in AGP |
| --- | ---: | ---: |
| 32 bpp, Z24S8 | 44.1 fps | 46.0 |
| 32 bpp, Z16 | 54.0 | 54.3 |
| 16 bpp, Z16 | 61.6 | 57.8 |

`tex32=0` (the default) keeps textures uploaded without an explicit size in 16-bit formats in 32 bpp too: fewer bytes per texel, and the difference shows only in smooth gradients. `tex32=1` gives the full 8 bits.

`bgdefer`, `alphazero`, `guard`, `texstrip` and Flip with three buffers work the same way in 32 bpp. `bgdefer` computes its thresholds for Z24 as well. With Z24S8, `sqclip` and `alphaclip` needed a different method (section 5).

## 2. Where the time goes

`PIPETEST f`: two 1024×768 offscreen layers, one color without textures, time in µs. Two runs agree within 1%.

| Color and Z | no Z | Z rejects | Z test | Z test and write | write without test |
| --- | ---: | ---: | ---: | ---: | ---: |
| 16 bpp, Z16 | 6046 | 3655 | 8781 | 12,784 | 8380 |
| 32 bpp, Z16 | 7252 | 3797 | 12,508 | 16,911 | 12,090 |
| 16 bpp, Z24S8 | 6046 | 7244 | 11,833 | 20,630 | 12,098 |
| 32 bpp, Z24S8 | 7252 | 7239 | 15,464 | 24,945 | 16,553 |

- **Memory is the limit** (certain). Test and write move 6, 8 and 12 bytes per pixel (16/Z16, 32/Z16, 32/Z24S8), about 740–760 MB/s each time. `GLBENCH p` shows the same with textures:

  | µs per 1024×768 layer | 16/Z16 | 32/Z16 | 32/Z24S8 |
  | --- | ---: | ---: | ---: |
  | color only | 2045 | 2252 | 2264 |
  | Z test and write | 5423 | 7848 | 12,764 |
  | rejected by Z | 1463 | 986 | 3473 |
  | two textures with Z (Quake 3 world) | 9876 | 8843 | 13,130 |
  | two textures, Z and additive blending | 8886 | 11,149 | 13,297 |
  | alpha blending | 5152 | 8408 | 10,597 |

- **Screen refresh** at 1024×768 in 32 bpp and 60 Hz takes 189 of about 870 MB/s, twice as much as in 16 bpp (calculated). That is why a 1024×768 Quake 3 frame takes 2.95 times as long as a 640×480 one with 2.56 times the pixels.
- The “24-bit” Z format (0x2C28 bits 16–17 = 1) really stores 16 bits and is no faster (certain).

**CPU.** Both color depths share the triangle and state change code, so the first version of the 32 bpp
support also slowed 16 bpp down by about 1%. The causes (certain, `cpuprof=1` and the machine code):

- After a dozen conditions with `return`, GCC treated the rest of `hw_tri` as cold code, optimized it for
  size and copied every vertex with `rep movsl`, which is slow on a Pentium III. Rare branches are now marked
  (`RARE` in `gl/hwtri.c`), and the additions for Z24S8 and `coverage` have their own functions.
- A state change read several new cache lines at about 80 clocks each. Only the mode that needs them does
  that now, and a texture that has not changed since its last use no longer checks all its mipmap levels
  every time (`hwtex_validate`).

Quake 3 640×480 in 16 bpp: 61.7 fps against 61.4 before the 32 bpp support (averages of five alternating
pairs of runs). The difference is within the spread of single runs (±0.7), so 16 bpp has lost nothing.

## 3. Z slices (`zslice`)

A full Z24S8 Clear costs the chip as much as a whole color layer: about 3.6 ms at 1024×768. It can usually be skipped. The window Z range 0…1 then occupies not the whole buffer but one of N equal slices, and each new frame gets the next slice, closer to the viewer. Everything left over from earlier frames lies farther than the current slice, so to the Z test it looks cleared to 1. Only after N frames is a real clear needed.

- **When it applies.** Clear of the whole buffer to 1, Z24S8 format, stencil untouched or cleared to the value the whole buffer already holds. Otherwise the ICD clears normally and starts again from the first slice. `zslice` does not work together with `zskip` or `coverage` (they compute Z over the full range).
- **Z exactly equal to 1.** “Farther than the slice” and “equal to 1” differ for the LESS, EQUAL, GEQUAL and NOTEQUAL tests. When a program draws at Z = 1 with such a test, the ICD first writes an exact 1, once per frame, wherever nothing has been drawn. A program that keeps doing this gets ordinary clears after 16 such frames. Game skies use LEQUAL and do not trigger it.
- **Software rendering and Z readback** convert the values in `gl/surf.c`, so the program sees the usual 0…1. The `glPolygonOffset` unit is the smallest difference within a slice.
- **Margin.** The nearest 1/64 of a slice stays empty so that chip rounding cannot reach the next frame's range.
- **Gain.** Quake 3 1024×768: 86.9 → 81.8 s, or −3.8 ms per frame. 640×480: 29.4 → 28.1 s (−1.0 ms). In light 640×480 frames the chip then waited for the CPU, so the full saving does not show.
- **Image.** In 12 Quake 3 frames `zslice=8` differs from `zslice=0` by 1–121 of 307,000 pixels, about the same as two identical runs (0–110, section 4).

## 4. Z precision in the chip

- **Vertex Z conversion** (`PIPETEST z`, certain): the chip stores the integer part of z·2²⁴, and 1.0 as 0xFFFFFF. Z16 holds the top 16 bits of the same number. The ICD now computes the Clear value the same way, so clearing to an intermediate Z matches drawing at that Z.
- **Interpolation in Z24S8** (`GLBENCH d` with a 24-bit format, about 5200 degenerate, thin and steep triangles, 17,500 pixels, certain): at most one 2⁻²⁴ unit above the largest vertex Z and never below the smallest.
- **Two textures with the Z test:** the known chip defect ([41](41-texture-strips-plan.md), stage 0: isolated pixels get a neighbor's Z, different ones every time) also occurs in 32 bpp. Because of it, two identical `demo001` runs differ in a 640×480 frame by 0–110 of 307,000 pixels. It shows about four times as often with Z24S8 as with Z16: the `GLBENCH n` scenes have 132–223 wrong pixels instead of 26–63 (certain), because a neighbor's Z differs more often in 24 bits than in 16 (likely).

## 5. Lights and large sprites with 24-bit Z (`sqclip`, `alphaclip`)

Both optimizations limit drawing to the part of a triangle where its texture changes anything. In 16 bpp `sqclip` cuts the triangle on the CPU, and `alphaclip` narrows the scissor. With Z24S8 both lost pixels: Quake 3 dynamic lights (a second pass with the EQUAL test) had a raster of holes. The same happened to sprites lying exactly on a wall, and to the Z24S8 format in 16 bpp.

**Cause** (certain, `GLBENCH E` and `G`, 800 random triangles, 640×480 and 1024×768):

| Change made to the same triangle | Effect on Z |
| --- | --- |
| vertex order | none |
| left, right and bottom scissor edges | none |
| top scissor edge (0x2C80 bits 16–26) | up to 3 steps of 2⁻²⁴ plus a slope term: up to 1/1900 of \|dz/dx\| at 640×480, 1/1350 at 1024×768 |
| new vertices from clipping | a step or more, depending on rounding |

The top edge changes the row where the chip starts its calculation. The error grows with the number of skipped rows, as if the edge slope had about 20 fractional bits (likely). Z16 cuts these steps off, so 16 bpp shows only isolated pixels.

**Solution.** The chip gets the whole, unchanged triangle, and the scissor leaves horizontal bands of it around the lit part (`gl/sqband.h`, at most 16 bands, the number chosen by cost). When a band has a narrowed top, the triangle is drawn with the LEQUAL test and a Z that is nearer by 4 steps plus |dz/dx|/512, which is more than the error. That is usually less than 1/10 of the smallest Z16 step.

An EQUAL test can be replaced this way only if the same triangle has already written its Z with a LESS or LEQUAL test, because then the buffer holds nothing farther away. The ICD therefore remembers hashes of the vertices of large triangles since the last Z clear. Without that proof the top stays open and the triangle is drawn in one rectangle. Triangles that write Z are never narrowed. The vertical strips of `texstrip` change only the left and right edges, so they are safe with both Z formats. With Z24S8 `alphaclip=1` and `alphaclip=3` work like `alphaclip=2`.

A program that itself changes the top edge of `glScissor` between passes with the EQUAL test hits the same chip error. The driver does not correct that.

| Quake 3 `demo001`, 32 bpp, Z24S8 | 640×480 | 1024×768 |
| --- | ---: | ---: |
| `sqclip=0` | 30.6 s | 90.8 s |
| one rectangle with an open top | 29.8 | 88.4 |
| bands with a narrowed top where there is proof (current) | 29.4 | 86.9 |
| always narrowed, without the Z correction (upper bound, image with holes) | 29.4 | 86.5 |

**What remains.** A narrowed top also moves the start of an edge by a fraction of a pixel. A pixel whose center lies exactly on a triangle edge may get no light, or get it twice. The `GLBENCH l` scenes have 12–21 such pixels out of 307,000 (before the fix about 2000 lacked light). In 12 Quake 3 frames the difference from `sqclip=0` is 0–135 pixels, and between two identical runs it is 0–110.

Z16 still uses geometry clipping because it is faster. On very steep surfaces (35,000 steps of 2⁻²⁴ per pixel in `GLBENCH B`) it loses 1–3% of the lit pixels, on ordinary ones up to 0.2%. This was already so before 32 bpp support.

## 6. Tried without gain

| Idea | Result |
| --- | --- |
| Writing without the Z test (ALWAYS) where a pixel is known to be nearest | One third cheaper, but the per-tile proof covers only 0.05 screens per frame out of a possible 1.27 (model on a `demo001` trace, 43 frames) |
| Distance between color and Z (SDRAM banks), `PIPETEST g`, 50 distances | time changes by at most 1.5% |
| 0x2C84 bit 29 in 32 bpp | no effect on time or image |
| `zskip=2`, `zskip=4`, `texstrip=2` with Z24S8 | 640×480 45.9–46.0 fps, 1024×768 15.6 fps, i.e. unchanged |
| `frontsort=1` | sorts only with Z16, so it does nothing with Z24S8 |
| “24-bit” Z buffer | see section 2 |

## 7. Bug fixed: swrast with Z16 wrote to DOS memory

The new test exposed a bug older than 32 bpp support, present in 16 bpp too. Stippled (`GL_LINE_STIPPLE`) and smooth (`GL_LINE_SMOOTH`) lines are drawn by swrast. With the Z test on and a Z16 buffer, Mesa took the buffer address from `rb->Data`, which is empty in our buffers, so it read and wrote memory starting at address 0. In Windows 98 that is the memory of DOS and 16-bit modules. The result: lines without a correct Z test and a risk of hanging the system. On the Tecra the test overwrote 61 bytes of `TRID_KEY.DLL` code in memory (the file on disk was intact); they were restored without a restart and checked against the file.

The fix: Z buffers no longer hand Mesa a pointer (`gl/surf.c`, `get_pointer`), and the patch `gl/mesa-patches/0006` allows two fast triangle functions only for Mesa's own buffers. After the fix the same test leaves DOS memory unchanged and passes.

## 8. Verification

| What | Result |
| --- | --- |
| `GLBENCH B` with Z24S8: 32 bpp with and without alpha, 640×480 and 1024×768, `zslice` 0, 2, 8 and 16, plus 16 bpp | 0 errors. It checks Clear, every blending pair, masks, stencil, lines and a second layer on its own surface (36 `overlay` scenes) numerically |
| `GLBENCH B` with Z16, 32 and 16 bpp | 0 errors except light on steep surfaces (section 5) |
| the same test on earlier ICD builds | detects both versions of the fixed bug: `sqclip` with a narrowed top and no Z correction gives 11 errors, with a constant correction 6 |
| `GLBENCH` scenes in 32 bpp against the same ones in 16 bpp, 37 images | color differences from rounding to RGB565, up to 25/255. Only pixels on light edges (10–17 per frame, section 5) and chip noise (section 4) differ more |
| 640×480 window on a 32 bpp desktop, 9 images | up to 10/255 from 16 bpp |
| **16 bpp, ICD before the change and new**, 46 `GLBENCH` images | 42 identical, 8–32 pixels in 4, the same as between two runs of the new ICD |
| Quake 3 `demo001`, 12 full 32 bpp frames | `sqclip` and `zslice=8` within chip noise |
| other programs in 32 bpp, 640×480, fullscreen | GLExcess, 12 scenes with Z16: 1605 XSMarks (16 bpp: 1744 with the ICD of 21 Dec). Quake 2 Demo, Z24S8: 40.6 fps. Serious Sam Demo, Z24S8, 100 s of intro and demos: 33.8 fps (16 bpp: 48.3). The chip draws everything and the log has no errors |
| off-screen buffers (`GLBENCH w`), XRGB8888 and ARGB8888 | 0 errors |

## 9. Reproducing

```sh
make -C gl && make -C tools/tecra/bench
python3 -I tools/tecra/tecractl.py put gl/build/tridgl.dll 'C:\WINDOWS\SYSTEM\TRIDGL.DLL'
tools/tecra/q3/glini.sh "log=1;zslice=8"
python3 -I tools/tecra/tecractl.py run --timeout 60 'C:\TRIDTEST\GLBENCH.EXE' 'C:\TRIDTEST\GLBENCH.TXT' hAsDB
python3 -I tools/tecra/tecractl.py run --timeout 60 'C:\TRIDTEST\PIPETEST.EXE' 'C:\TRIDTEST\PIPE.TXT' f
tools/tecra/q3/q3run.sh q32 r_fullscreen 1 r_mode 6 r_colorbits 32 r_depthbits 24 r_stencilbits 8
```

- `GLBENCH` letters: `h` fullscreen 32 bpp, `H` 1024×768, `A` alpha, `s` stencil, `D` 24-bit Z, `B` correctness test (its `overlay` part checks lights and sprites on their own surface), `E` and `G` what changes the Z of the same triangle.
- `tools/tecra/tests/sqband.c` checks the bands from `gl/sqband.h` on the Mac (about 15,000 random triangles, pixel by pixel). The command is in the file header.
- Quake 3 saves `r_colorbits`, `r_depthbits` and `r_stencilbits` in `q3config.cfg`, so always pass all three when measuring.
- Take GDI screenshots (`GLBENCH z`) with `flip=0;lazyfinish=0`. With Flip, GDI sees a different buffer, and with `lazyfinish=1` it may read the screen before the ICD's thread starts the last copy.
- Local results: `work/results/gl32/`, `work/results/q3/`.
