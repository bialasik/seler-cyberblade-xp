# Direct3D in Need for Speed III: implementation plan

25 Dec 2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL `new` + original 6.50.6046 · [Polish version](../docs-pl/44-plan-nfs3-d3d.md)

**Status: steps 1, 2 and 3a are done and measured on the Tecra** (options `z16`, `maxq` and `opaque`; results in sections 2a, 3a and 4a). `maxq=2` and `opaque=1` are the defaults; `z16` is off (it changes the image). The textures for step 3b are counted (section 4b): the gain is 1.7–2.1 ms per frame. Step 3b is done as the `texopaque` option, off by default ([46](46-direct3d-plan.md) section 3d). Step 4 is open. The measurements and the frame time breakdown are in [33, section D9](33-d3d-plan.md).
This document analyses the code that has to change and derives the steps from it. The chip limits the game, not the CPU, so the
plan reduces the chip's work (steps 1 and 3) and the display latency (step 2).

| Step | Change | Frame: typical / heavy 16 bpp / race start 32 bpp | Image | Size of the change |
| --- | --- | --- | --- | --- |
| today | | 35.2 / 44.6 / 60.6 ms | | |
| 1 | report only a 16-bit Z buffer | 28.8 / 35.6 / 52.0 ms | 0.03–0.05% different pixels | a dozen or so lines |
| 2 | at most one frame in the queue | same; latency halved | unchanged | a few dozen lines |
| 3a | no blending when there is no texture and alpha = 255 | 27.0 / 33.8 / 47.6 ms | unchanged | new file, `DrawPrimitives2` parser |
| 3b | the same for opaque textures | limit 23.2 / 28.3 / 40.7 ms; measured −1.3 to −2.4 ms at 16 bpp and −4.8 ms at 32 bpp ([46](46-direct3d-plan.md) section 3d) | practically unchanged | texture tracking |
| 4 | make the game remember 16 bpp | today 16 bpp frames are 1.7 times shorter than 32 bpp | | outside the driver |

Times were measured on replayed frames (`FRAMEBENCH.EXE`); each step includes the previous ones.

## 1. What the code analysis showed

For Direct3D our HAL is only a proxy so far: `DrawPrimitives2` reaches the original driver unchanged, and `impl_flip` also hands the
work to the original while a D3D context is alive (`hal/newhal.c`). Everything below therefore describes the original driver.

| Place | How it works | Meaning for the plan | Confidence |
| --- | --- | --- | --- |
| D3D device description | A constant template in the original's data. Every `DriverInit` copies it into the `D3DHAL_GLOBALDRIVERDATA` structure that `DDHALINFO` points to. `dwDeviceZBufferBitDepth` = 0x500 (16 and 32 bits) | Changing one field after `DriverInit` is enough. With the option off, the next `DriverInit` restores the old value by itself | certain |
| `ZPixelFormats` list | A separate table for DirectX 6 and later: Z16, Z24S8, Z32 | Leave it alone, games look for stencil there | certain |
| Choice in the game (`dx5a.dll`) | Takes the deepest reported Z: 32, then 24, then 16. It does not check color depth | After step 1 the game will pick Z16 by itself | certain for the game's code |
| Exception for `NFS3CLASS` | Only changes the number of texture formats (14) | The original has nothing about Z or blending for this game | certain |
| List ring | 4 buffers according to the original's counter, but in the game 3 closed lists wait besides the one being drawn (measured with `GPUBUSY`, 25 Dec 2026). Flip closes the frame's buffer and waits only when none is free. The next buffer starts when the chip is idle, and only from inside a driver call | When Flip returns, the chip is drawing frame n−3 while n−2, n−1 and n wait | certain: code, docs/05, and each of 1064 Flips in the game waited |
| Original `GetFlipStatus` and `GetBltStatus` | With a D3D context and command lists, asking whether a Flip or blit has finished always returns "done". The `CANFLIP` query shows a running list transfer but not how many frames are waiting | A program cannot see the queue length, so the driver has to shorten it. NFS3 does not ask anyway (0 calls in the measurements) | certain |
| `DirectDrawLagFix` in the game | Calls `SetAppCompatData` in `DDRAW.DLL`, a function from newer Windows versions | Most likely does nothing on Windows 98; the measurements show no trace of it | likely |
| `ALPHABLENDENABLE` | Changes bit 1 in the shadow copy of register 0x2C04, sent before the next primitive | Inserting state into the command stream is enough, without touching the original's context | certain |
| **Dithering** | With blending enabled the original turns dithering off (bit 0 of register 0x2C04) | **Once blending is off, dithering could come back and change the image.** Step 3 must turn it off explicitly | certain |
| `DrawPrimitives2` data | From the command buffer the original takes only the address, offset and length | We can pass our own corrected copy | certain |
| Calls made by the game | 111–180 per frame, typically 78 B of commands (5358 B at most) and about 35 vertices; flags 0x9, 0xC, 0x8, never `EXECUTEBUFFER` | Copying is cheap and the vertices are in system memory | certain, event recording |

## 2. Step 1: 16-bit Z only (`[new] z16=1`)

- In `new_init`, after every `DriverInit`: for both devices take `DDHALINFO.lpD3DGlobalDriverData`, check `dwSize` (0xC0) and keep only
  `DDBD_16` in `hwCaps.dwDeviceZBufferBitDepth`. Do nothing if that bit is not there.
- Read the option at every `DriverInit`, like `bus128`.
- The option changes the image, so by project rule it is off by default. Enable it on the Tecra after testing.
- The rule is general, with no per-game detection: it affects every game that chooses Z from this field (DirectX 5 and older), also at 32 bpp.

**Checked:** the runtime reads the field after our change. `ZCAPS.EXE` with `z16=1`: the DirectX 5, 6 and 7 interfaces return `dwDeviceZBufferBitDepth`
= 0x400 instead of 0x500, and the format list (Z16, Z24S8, Z32) stays the same. With the option off again, the next program sees 0x500.

**Effect on other games** (read from the code of `D3DIM.DLL`, `D3DIM700.DLL`, `DDRAW.DLL` and `D3D8.DLL` from the Tecra and of the games; the field and the list were also checked on the Tecra):

| Games | Where Z comes from | Effect of the option | Certainty |
| --- | --- | --- | --- |
| DirectX 6, 7 and 8 | the `ZPixelFormats` list. The runtime uses the field only when the driver gives no list, and ours does | none: Z24S8, Z32 and stencil stay, and there is no gain either | certain for the runtime |
| DirectX 5 and older, taking the deepest Z (32, 24, 16) | the field | Z16. NFS3 (`dx5a.dll`), Carmageddon 2 Demo (`d3d.bdd`, `hardware_d3d.bdd`) and two 3dfx demos (`race.exe`, `wiz.exe`) choose this way | certain for the game code |
| DirectX 5 and older, taking Z16 | the field, or fixed | none | certain |

- The runtime does not compare the Z buffer with this field: `CreateDevice` and a render target change check only the color depth. Creating Z24 or Z32 therefore still works.
- **Precision.** With the near plane at 1 m and the far plane at 1000 m, one Z16 step is 4 cm at a distance of 50 m, 15 cm at 100 m and 1.4 m at 300 m. With
  the near plane at 0.1 m it is about 10 times larger. Surfaces closer together than that can flicker: road markings, distant buildings, flight simulators.
- **Gain** goes to games limited by fill. Measured only in NFS3. In OpenGL the same chip goes from 15.5 to 21.3 fps at 32 bpp (Quake 3,
  1024×768, Z24S8 → Z16, [42](42-opengl-32bpp.md)). At 1024×768 the buffer takes 1.5 MB instead of 3 MB, which leaves more room for textures.
- **Rejected: following the color depth** (Z16 only at 16 bpp). A game may read the field before it sets its mode, and the result would depend
  on the desktop depth (likely).

**Risk:** flickering of distant surfaces in some DirectX 5 games. A game that accepts only a 32-bit Z buffer may not start; none of those checked
does. Before the option becomes the default, go through NFS3 and Carmageddon 2 Demo (old path) and 3DMark 2000 (new path, must stay unchanged).

## 2a. Results in the game (25 Dec 2026)

NFS3, 1024×768×16, `nfsrun.py` (same track, car standing at the start for 5 s, then full throttle for 8 s), chip busy in 99.1–99.7% of samples:

| Options | Start | Driving | Flip (waiting), start |
| --- | --- | --- | --- |
| old HAL | 35.6 ms | | 22.8 ms |
| none | 36.3 ms (27.5 fps) | 34.7 ms (28.8 fps) | 22.7 ms |
| `z16=1` | 29.8 ms (33.6 fps) | 28.3 ms (35.3 fps) | 16.3 ms |
| `maxq=1` | 36.0 ms (27.7 fps) | 33.8 ms (29.6 fps) | 24.7 ms |
| both | 29.8 ms (33.6 fps) | 28.3 ms (35.4 fps) | 17.4 ms |

At 1024×768×32 both options shorten the frame at the start from 60.4 to 52.9 ms (plan: 52.0) and while driving from 59.5 to 51.3 ms. Latency
there drops from about 300 to about 105 ms.

Other programs, both options against none:

| Program | Result | Notes |
| --- | --- | --- |
| 3DMark 2000 (DirectX 7, Z16, 1024×768×16) | 1664 against 1668 points (−0.2%) | without the options the score equals the old HAL |
| Carmageddon 2 Demo (DirectX 5, 640×480×16) | chip busy 25.8 against 33.6% of the time, frame 34.8 against 39.9 ms | the starting place is random, so the frame times are only indicative; image correct |

Carmageddon 2 ends with a program error at the same address on exit, with and without the options. Switching NFS3 from the race to the desktop
and back works. The `GPUWD.EXE` watchdog was not used: with a D3D context it does nothing, and the original driver resets the chip itself.

The predicted 28.8 ms came out as 29.8 ms, within the accepted 10%. The opponents and the exact start moment differ slightly between runs, so
differences below 1 ms mean nothing. The screenshots show no image errors.

## 3. Step 2: shorter queue (`[new] maxq=N`)

- In `impl_flip`, after the original Flip returns with a live D3D context and lists enabled: count the buffers that are closed but not
  started yet (from `RVA_KICKBUF` to `RVA_CURBUF`) and start them with the original's function (RVA 0xE9A4) until at most `N − 1` are
  left. That function waits for the chip to become idle by itself.
- `N` = 1: the chip draws the current frame and nothing waits. `N` = 4 or 0: as in the original. Option missing: 2 (section 3a).
- The addresses are known only for HAL 6.50.6046, so the same version check applies as for the rest of `new` mode.

Before the measurement the simulation assumed 4 frames from input to display. There are really 5, so the gain is larger than in the first version of
the plan. Latency is counted from the return of Flip to the end of drawing the next frame, from the queue length and the frame time:

| Run (race start, 1024×768×16) | Frame | Lists waiting after Flip | Frames to display | Latency |
| --- | --- | --- | --- | --- |
| no options | 36.3 ms | 3 | 5 | about 180 ms |
| `maxq=1` | 36.0 ms | 0 | 2 | about 72 ms |
| `z16=1`, `maxq=1` | 29.8 ms | 0 | 2 | about 60 ms |

In none of the 1052 frames did the CPU work longer than the chip, which is why the shorter queue costs nothing here.

**Risk:** in games where the CPU sometimes takes longer than the chip, `maxq=1` removes the reserve and can lower the frame rate. `z16=1` and
`maxq=1` together cost 0.2% in 3DMark 2000.

**GTA III, a game limited by the CPU** (25 Dec 2026, the same 30 s of the intro, `gtarun.py -s 30 -p 3`, two runs each in the order
without, with, with, without; `z16`, `opaque` and `texup=2` on):

| | without `maxq` | `maxq=1` |
| --- | --- | --- |
| Average frame | 34.17 and 34.17 ms | 34.27 and 34.27 ms (+0.3%) |
| Frames longer than 45 ms | 6 and 6 | 7 and 7 |
| Flip, average | 1.3 ms | 2.0–2.3 ms |
| Samples with more than one list waiting for the chip | 14–18% | 0% |

Almost all of the cost falls in one three-second scene that the chip limits anyway (38.5 → 39.2 ms). The game has a 30 fps limit and stays at
it for about 20 of the 30 s, so this does not show what `maxq` costs in a CPU-limited game without such a limit. 3DMark 2000 did.

## 3a. Why `maxq=2` is the default (25 Dec 2026)

3DMark 2000, 1024×768×16, no vsync and no frame limit. The total score hardly changes, but single tests do:

| Test | `maxq=0` (2 runs) | `maxq=1` (5 runs) | `maxq=2` (1 run) |
| --- | --- | --- | --- |
| 3DMark result | 1668, 1668 | 1662–1664 | 1668 |
| Helicopter, High Detail | 9.7 fps | 9.4–9.5 fps | 9.7 fps |
| Adventure, High Detail | 23.2–23.3 fps | 23.0–23.1 fps | 23.3 fps |
| 32MB Texture | 68.3 fps | 64.6–65.2 fps | 67.5 fps |

So `maxq=1` takes 2–5% where the CPU sometimes works longer than the chip. One spare frame (`maxq=2`) removes almost all of that (1% remains in the
texture test). "CPU Speed" is not in the table, because it also depends on `guard` and varies between runs.

| NFS3 1024×768×16, `z16` and `opaque` | Frame at the start | Driving | Frames until display | Latency at the start |
| --- | --- | --- | --- | --- |
| `maxq=0`, calculated for the same frame time | | | 5 | about 140 ms |
| `maxq=2` | 27.8 ms | 25.6 ms | 3 | about 84 ms |
| `maxq=1` | 28.2 ms | 26.0 ms | 2 | about 56 ms |

These times are with `z16=1`. With the default settings alone (`opaque=1`, `maxq=2`, `z16=0`) the race start takes 34.3 ms (29.2 fps) and driving 32.0 ms (31.2 fps); with none of the options the race start takes 36.3 ms (27.5 fps).

GTA III, 20 s of the intro: 34.68 ms with `maxq=2`, 34.68–34.73 ms with `maxq=1`. For the lowest latency put `maxq=1` in `HAL.INI`; the settings page keeps that value.

## 4. Step 3: no needless blending (`[new] opaque=1`)

**Step 3a is done.** The command parser is in `hal/dp2.c` (no Windows calls), the
callback in `hal/newhal.c` (`impl_dp2`). The original receives a corrected copy of the game's commands.

1. **The state at entry** is read from the original's context at every call instead of being tracked between calls. State blocks, errors
   and aborted calls therefore cannot make it differ from what the original really holds. Within the stream the parser tracks it.
2. **Blending is needless** when it is `SRCALPHA`/`INVSRCALPHA`, the command draws triangles, all their vertices have alpha 255, edge
   antialiasing (`EDGEANTIALIAS`) is off, and:
   - 3a: stage 0 has no texture or has `COLOROP=DISABLE`. The original then turns off all texturing (certain, from the code), so the
     pixel's alpha is the vertex alpha;
   - 3b: the texture has no texels below full alpha, and the alpha operation is a selection or a multiplication.
3. **Before such triangles** the parser inserts `ALPHABLENDENABLE=0` and `DITHERENABLE=0`. It restores the game's values before the first
   other drawing command, before any command that is not a state change, and at the end of the call.
4. **The stream passes unchanged** when it contains an unknown command or a state block, with the `EXECUTEBUFFER` flag, with vertices in
   card or AGP memory (slow to read), and when the copy does not fit in 64 KB.
5. **The swap is only an offset**: `dwCommandOffset` relative to the command surface. After the call the fields are restored and
   `dwErrorOffset` is translated back to the game's stream.

In the captured NFS3 frames the sky and ground are 31–32 triangles in two groups, 0.59–0.79 of the screen, without texture or Z buffer.
Switching to textured groups changes register 0x2C04 anyway, so the insertions add no work for the chip.

`make -C hal test` compares 200,000 random streams with their corrected copies in a simple interpreter: the same drawing, the same final
state, blending off only where allowed. `d3dprof.py` shows the counters (changed and skipped calls).

The alpha test stays as it is. The copy buffer must be in a shared section because the HAL runs in many processes; Win16Mutex protects it.

**Additionally for 3b:** check texture alpha after changes (`Blt`, `Lock`/`Unlock`, the `TEXBLT` command) and store the result with the handle
from `CreateSurfaceEx`. Reading card memory is slow, so do it once per texture, preferably from the source during upload. The gain in
the table at the top assumed that all 1555 and 8888 textures are opaque. Section 4b shows how many really are.

## 4a. Results of step 3a (25 Dec 2026)

NFS3 1024×768, `nfsrun.py`, the same HAL, `z16=1` and `maxq=1` in both cases:

| Scene | `opaque=0` | `opaque=1` | Difference | Plan |
| --- | --- | --- | --- | --- |
| 16 bpp, start | 29.6 ms (33.8 fps) | 27.9 ms (35.8 fps) | −1.7 ms | −1.8 ms |
| 16 bpp, driving | 28.6 ms (34.9 fps) | 26.9 ms (37.2 fps) | −1.7 ms | |
| 32 bpp, start | 52.7 ms (19.0 fps) | 48.8 ms (20.5 fps) | −3.9 ms | −4.4 ms |
| 32 bpp, driving | 51.5 ms (19.4 fps) | 47.4 ms (21.1 fps) | −4.1 ms | |

About 2 of the 130–190 `DrawPrimitives2` calls per frame are changed; none was skipped or found unknown. The callback itself takes
0.15–0.25 ms per frame longer, but the CPU waits for the chip anyway.

**The image is unchanged (certain, 16 bpp).** Three frames captured from the game with `opaque=1`, replayed in `FRAMEBENCH` as the HAL sent them and with
blending restored, give the same image and Z buffer to the byte (the test uses white textures), and the chip needs 28.0 instead of 29.9 ms. The same test with dithering on gives
a different image, so clearing `DITHERENABLE` is necessary. In the captured lists the sky and ground have 0x2C04 = 0x028481C0 instead of 0x028481C2, while
the untextured lines of the gauges keep their blending.

| Other programs | Result |
| --- | --- |
| 3DMark 2000 (1024×768×16) | 1664 points with the option and 1664 without |
| Carmageddon 2 Demo | 0 changed calls: the game draws no such triangles; the image is correct, the error on exit is the same as without the option |

Switching NFS3 from the race to the desktop and back works, and the option keeps working afterwards.

## 4b. How many textures really are opaque (25 Dec 2026)

`nfsrun.py -t` records frame lists and the whole card memory during a race (`FBDUMP.EXE`, read only), and `texalpha.py` checks the alpha of every
texel in the textures the game drew from. NFS3 1024×768×16, Hometown, `z16`, `maxq` and `opaque` on. Area in screens per frame, only triangles
with a texture, `SRCALPHA`/`INVSRCALPHA` blending and vertex alpha 255:

| Textures | Start (48 frames) | Driving, place 1 (33) | Driving, place 2 (51) |
| --- | --- | --- | --- |
| 1555, every texel opaque | 0.55 (11 textures) | 0.53 (28) | 0.54 (4) |
| 1555 with cutouts (alpha only 0 or 1) | 0.25 | 0.39 | 1.00 |
| 8888 with intermediate alpha | 0.03 | 0.19 | 0.61 |
| 4444 with intermediate alpha | 0.01 | 0.01 | 0.01 |

- **Only 1555 textures are opaque**, about 0.55 of a screen in every place. All the 8888 and 4444 textures used have intermediate alpha.
- **Cutouts must keep blending.** The alpha test (greater than 0) rejects empty texels, but the filter produces intermediate alpha at the edges. Without
  blending, the edges of trees and fences would turn hard. The parts of these textures without cutouts cover 0.02–0.05 of a screen, so tracking parts of a texture is not worth it.
- None of the textures used with this blending changed between the two memory reads, a few seconds apart.

**The gain**, measured in `FRAMEBENCH` on frames from these recordings, with blending off exactly for the opaque textures:

| 16 bpp frame | Today | Step 3b | Difference | Step 3b without the alpha test |
| --- | --- | --- | --- | --- |
| start | 24.7 ms | 22.6 ms | −2.1 ms (−8.6%) | 22.6 ms |
| driving, place 1 | 28.3 ms | 26.3 ms | −2.0 ms (−7.2%) | 26.3 ms |
| driving, place 2 | 34.9 ms | 33.1 ms | −1.7 ms (−5.0%) | 33.1 ms |

This is about half of the upper limit. Turning the alpha test off adds nothing, so it stays. The 4–83 extra state changes per frame are already included. Not
measured in 32 bpp; in step 3a the gain there was 2.3 times larger.

**How textures reach the card:** while loading a race the game creates 261 surfaces and makes 518 `Blt` calls (229 µs on average), and never calls `Lock`.
The time fits a processor copy from system memory (likely; the source memory was not read out). The alpha can therefore be checked in the source, in `impl_blt`, without the slow read of card memory
(16 MB takes 2.6 s). A write through `Lock` or `TEXBLT` should simply return the texture to "unknown", that is, drawing with blending.

**Recommendation:** build 3b, but under the conditions in section 4c. The gain in NFS3 is similar to 3a (1.7 ms), the rule is general, and without certainty the image stays as today.

## 4c. The cost in other games: conditions for the `opaque` option

The solution has to be fast in every game, not only in NFS3. What is known so far:

- **Cost of step 3a:** 1.1–1.2 µs per `DrawPrimitives2` call (NFS3: 0.14 ms at 131 calls, 0.22 ms at 185). A game with a thousand calls per frame would pay
  about 1.2 ms of processor time (calculated). If the processor limits that game, this is a pure loss, because less work for the chip gains nothing there.
- **DirectX 7 and 8 games also upload textures with the `TEXBLT` command** in the `DrawPrimitives2` stream (the code that sends it is in `D3DIM700.DLL` and `D3D8.DLL`, certain; which
  games do so and how often is not measured). Checking only in `impl_blt` would give them no gain.
- **Games that stream textures while driving** (GTA III, for example) pay for the check during play, not while loading.

Conditions for 3b:

1. **Automatic switch-off:** when nothing could be changed for a few dozen frames, the HAL stops checking and tries again every few seconds. This is allowed at any
   moment, because the state is read from the original's context on every call.
2. **Format first:** textures without alpha (565, X888) are opaque by definition, with no texel reads.
3. **A limit per frame:** beyond a set number of KB, further textures become "unknown". A texture that changes repeatedly is no longer checked.
4. **Both upload paths:** `Blt` and `TEXBLT`, always from the source in system memory, never from the card.
5. **Criterion:** in a game limited by the processor, the frame with `opaque=1` is no longer than without it (within the spread), and neither is the longest frame. Check with GTA III
   (DirectX 8, installed on the Tecra), 3DMark 2000 and the Carmageddon 2 demo.

GTA III has been measured ([45](45-gta3-stalls.md) section 5): the CPU limits it, and `opaque` found not a single triangle to change in it. Step 3b would give it nothing, so its cost
must be close to zero.

## 4d. `opaque` switches itself off and is on by default (25 Dec 2026)

`dp2_gate_*` in `hal/dp2.c`. Over a window of 8 Flips the HAL counts `DrawPrimitives2` calls and the area of the triangles in which it turned blending off. Below 512 pixels per
call the chip's gain (about 3 ns per pixel) is smaller than the cost of checking (about 1.2 µs), so checking sleeps for 128 Flips and then tries again for one window. A window
without calls decides nothing. Without Flips (a game in a window) the window is 16,384 calls and the pause is 16 times longer. The image is the same in both states.

| | `opaque=0` | `opaque=1` | Checking asleep |
| --- | --- | --- | --- |
| NFS3 1024×768×16, start | 29.6 ms | 28.2 ms | 0% of frames |
| NFS3 1024×768×16, driving | 27.2 ms | 26.0 ms | 0% of frames |
| GTA III, 20 s of the intro, two runs each | 34.73 and 34.68 ms | 34.71 and 34.71 ms | 93–95% of frames |
| 3DMark 2000 (`maxq` 0 and 2) | 1668 | 1668 | not measured |

In NFS3 checking costs 0.7 µs per call; in GTA III the cost is lost in the spread between runs.

**The image does not change in 32 bpp either (certain).** The untextured triangles alone from six NFS3 frames, replayed in `FRAMEBENCH` with and without blending, give the same
image byte for byte, and the chip needs 2.8–4.5 ms less. Whole frames cannot be compared this way: the same list replayed twice differs from itself by 20–59 pixels.

The conditions of section 4c are therefore met for step 3a. Step 3b can use the same gate.

## 5. Step 4: the game returning to 32 bpp

Choosing 16 bpp is saved in `config.dat` on exit (0x16AC = 16), but after the next start the file contains 32 again. The place in `nfs3.exe`
that changes it is unknown. The simplest experiment is to check the file right after the start and after entering the Graphics menu. Until
then, select 1024×768×16 in the menu at every start.

## 6. Order and verification

1. Steps 1 and 2 together in one HAL build, as separate options. One Windows restart.
2. Step 3a, then the texture count (done), then 3b.

After each step, with the option on and off:

- NFS3 at 16 and 32 bpp: `d3dprof.py` (frame time, waiting in Flip, `DrawPrimitives2` time), a list recording and a screenshot.
- 3DMark 2000 and `D3DBENCH`: no slowdown. No image differences except with `z16`.
- Exit, restart, and switching to the desktop and back.
- The first run under the `GPUWD.EXE` watchdog.

A step is accepted when the frame time measured in the game is within 10% of the table at the top.

## 7. Rejected

- **Driver-generated mipmaps:** 1.1–1.7 ms, different image, more memory.
- **Shorter geometry and fewer state writes:** all geometry with state is 1.1–2.5 ms.
- **Lower CPU cost:** it is not the limit, and `DrawPrimitives2` takes 1.5–2.4 ms per frame.
- **Skipping the color Clear:** 1.7–3.6 ms, but the driver cannot know in advance that the game will paint the whole screen.
- **Our own `DrawPrimitives2` from scratch** (N3 in [06](06-new-hal-mode.md)): the steps above deliver the gain without it.
