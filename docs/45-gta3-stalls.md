# GTA III: 5-second stalls and texture streaming

25 Dec 2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL `new` + original 6.50.6046 · [Polish version](../docs-pl/45-gta3-zaciecia.md)

**Status:** the 5-second stalls are fixed and verified on the Tecra (`[new] guard`, on by default): 0 stalls in the intro instead of 6. The shorter hitches during
texture streaming have a different cause (section 4) and are not fixed yet.

## 1. Symptom

The game freezes every few seconds for a few seconds, worst in the opening movie. `D3DHANG.EXE` (an observer, read-only) counted 6 chip stalls in the intro, 47.6 s out of
63 s in total.

## 2. Cause of the stalls (certain)

- The HAL reports a coordinate range (guard band) of −2048…+2047. DirectX clips to it only the vertices it transforms itself. It leaves alone the ready-made vertices
  (XYZRHW) that the game passes directly in screen coordinates.
- GTA III draws its clouds this way. Their triangles reach x = 2057, 2420 and even 3812.
- **The chip stalls on a triangle with a vertex at x of about 2056 or more.** At 2049 it still draws. The left, top and bottom directions were not tried.
- The original driver waits about 5 s and resets the engine. After the reset it starts a list with a wrong length (0x234C = 0xFFFFE000) over leftovers in the buffer, which
  often causes a second stall of 5–15 s.
- Registers during a stall: 0x2120 = 4, 0x2370 = 0x100, 0x281C = 0x88081.

`FRAMEBENCH` runs on a list captured during a stall, under the `GPUWD.EXE` watchdog:

| List | Result |
|---|---|
| as in the game | stall |
| as in the game, without palette changes | stall |
| x clipped to 2047, with and without palettes | 2.28 ms, correct image |
| right edge at 2046, 2047, 2048, 2049 | draws |
| right edge at 2056 | stall |

The texture palette and the order of 2D and 3D commands, suspected from the OpenGL work ([07](07-opengl.md)), are not to blame here.

## 3. The fix: the `guard` option

`dp2_guard` in `hal/dp2.c` scans the vertices of every `DrawPrimitives2` call. It clips triangles and lines that leave −2048…+2047, and the original driver receives a
corrected copy of the commands. The rule is general and does not recognise games.

- **Image:** only the part far outside the screen is cut (a render target has at most 2048 pixels). Z and colours are interpolated linearly, textures with perspective.
  Triangles within the range stay unchanged and in the same order.
- **Cost:** 12 ns per vertex (measured), about 0.36 ms per frame in GTA III (30 thousand vertices, 1% of the frame). The whole array is scanned only when the commands
  use at least as many vertices as it holds.
- **On by default**, because it removes a chip hang; `guard=0` in `[new]` restores the original behaviour.
- **Not covered:** vertices in video or AGP memory (too slow to read by the CPU; the HAL does not use them with `VertexBufEnable`=0), unknown commands, and commands that do
  not fit in 64 KB after clipping. The `GUARD` event counts the latter two.
- A call with a clipped triangle does not go through `opaque`.

`make -C hal test` checks 150 thousand random streams: nothing leaves the range; the area, position, Z, colours and textures of clipped triangles match an independent
calculation; corrupted streams do no harm. The test detects 14 out of 14 deliberately introduced bugs. During the work it also found two real ones: an endless loop on an
unknown command after a clipped triangle, and wrong alignment after an empty command with inline vertices.

**Results on the Tecra** (25 Dec 2026, HAL `d89eefa8d25948f1`, `z16`, `maxq` and `opaque` on):

| Test | Without `guard` | With `guard` |
|---|---|---|
| GTA III, 60 s of the intro: chip stalls | 6, 47.6 s in total | 0 |
| GTA III, the scene with the stall, 10 s | the game stands still | 28.1 fps, longest frame 67 ms; 206 clipped triangles, 0 uncorrected calls |
| NFS3 1024×768×16, race start | 28.1 ms | 28.3 ms |
| NFS3 1024×768×16, driving | 26.9 ms | 27.0 ms |
| 3DMark 2000 | 1664 points (driver before the change) | 1662 points |

`tecractl.py stats` shows the `guard` group from the previous game start: the group list is published at `DriverInit`, while the option is read at the first D3D context.

## 4. Second cause: hitches during texture streaming (not fixed)

While running there were 23 such frames in 21 s, and 16 in 8 s in one intro scene, 58–82 ms each instead of 34. DirectX 7 and 8 games upload textures with the `TEXBLT` command
inside the `DrawPrimitives2` stream. The original driver then closes the list, waits for the previous frame, starts the part of the current frame drawn so far, waits for that too,
and only then copies with the CPU. One call took up to 47 ms in the measurement; the split between waiting and copying is not measured yet. NFS3 uses `Blt`, so it does not show
there.

Idea: the HAL copies the texture itself, without waiting, when no list in flight uses the destination memory. Otherwise the original path stays.

- **When a list is finished:** the original starts every list only when the chip is idle (certain, all three places in the code). So at most one started list is in flight, plus
  those waiting.
- **Who uses the memory:** the number of the last list for every 4 KB page, recorded when a texture is set. This also covers memory left by destroyed textures.
- **Risk:** a 2D operation right after a triangle stalls the chip while the CPU writes to video memory ([07](07-opengl.md), cause B). Clearing the screen at the start of a list is
  safe, because the chip is idle then. When a list in flight has a clear or a copy after a triangle, the original path stays.
- **Plain formats only** (8, 16 and 32 bits) from system memory; DXT, cube maps and copies within video memory stay with the original.

## 5. What limits GTA III (640×480×16, `z16`, `maxq`, `opaque`)

| | Value |
|---|---|
| Frame | 39–43 ms (23–26 fps) |
| `DrawPrimitives2` | 12.7–12.9 ms, 52–117 calls |
| Rest of the game on the CPU | 26–30 ms |
| Vertices per frame | 32–39 thousand |
| Chip busy | 88–96%, but the queue is empty |

The game is limited by the CPU, unlike NFS3. `opaque` found nothing to change here, so step 3b would give this game nothing and its cost must be close to zero
([44](44-nfs3-d3d-plan.md) section 4c).

## 6. Tools

- `python3 -I tools/tecra/gta3/gtarun.py NAME [-s SEC] [-o option=value]`: the game from start through the intro under `D3DHANG.EXE`; results in `work/results/gta3/`.
- `python3 -I tools/tecra/gta3/hanglist.py`: breaks down the command lists captured during a stall.
