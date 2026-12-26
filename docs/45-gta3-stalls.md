# GTA III: 5-second stalls and texture streaming

25 Dec 2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL `new` + original 6.50.6046 · [Polish version](../docs-pl/45-gta3-zaciecia.md)

**Status:** the 5-second stalls are fixed and verified on the Tecra (`[new] guard`, on by default): 0 stalls in the intro instead of 6. The shorter hitches during
texture streaming are removed by `[new] texup=2` (section 4, on by default after v0.2.3): 0 instead of 19 in 8 s. Longer play in the city was not tested.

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

## 4. Second cause: hitches during texture streaming (option `texup`)

In one intro scene 16–19 frames in 8 s took 58–83 ms each instead of 34. DirectX 7 and 8 games upload textures with the `TEXBLT` command inside the `DrawPrimitives2`
stream. The original driver then closes the list, waits for the previous frame, starts the part of the current frame drawn so far, waits for that too, and only then
copies with the CPU. One call took up to 47 ms. NFS3 uses `Blt`, so it does not show there.

**Fix:** `hal/texup.c` copies the texture itself and takes the command out of the stream (source 0, which the original skips) when neither the current list nor a waiting
one uses the destination memory. Otherwise, and for DXT, cube maps, copies within video memory and unusual formats, the original path stays.

- `texup=1`: copies only once the chip has finished the started list (without closing the current one).
- `texup=2`: also while the chip is drawing, when the started list does not use the destination.

**Why this is safe:**

- **When a list is finished:** the original starts every list only when the chip is idle (certain, all three places in the code). So at most one started list is in
  flight, plus those waiting.
- **Who uses the memory:** every texture set appends its handle to a log. Before a copy and before every `CreateSurfaceEx` (the only place where the original changes its
  texture table) the log is settled into address ranges with the number of the last list. This covers memory left by destroyed textures.
- **Writing while drawing:** a 2D operation right after a triangle can stall the chip while the CPU writes to video memory ([07](07-opengl.md), cause B). When the started
  list has a clear or a copy after a triangle, `texup=2` waits like `texup=1`.
- **Texture cache:** we never write to a texture set in the current list, so the chip reads it afresh exactly as after the original's copy.
- **When something is unknown** (a second context, rendering to a texture, `Blt`, a state block, an unknown command): everything up to the current list counts as used.

**Cost** (difference in `DrawPrimitives2` time in the same scene, `dp2cost.py`):

| Game | Per call | Per frame |
|---|---|---|
| NFS3 (streams nothing) | 0.3 µs | 0.06 ms |
| GTA III | 15.8 µs (small 1.3 µs, large 24 µs) | 0.33 ms of 34 |

The first version cost 2–54 µs per call. What helped: a log instead of table entries while drawing (the Tecra's memory takes about 0.3 µs to deliver an uncached line), a
single pass over the stream shared with `guard`, and a table of command lengths instead of a `switch`. Until the game sends its first `TEXBLT`, textures are not tracked. A
note for later: the HAL has no CRT, so a four-byte `memcpy` is a function call, and in this loop it doubled the time.

`make -C hal test` simulates 9 thousand games: the ring of lists, a chip that draws with a delay, textures destroyed and created in the same memory. Every triangle checks that
it sees the texture in the game's order. The test catches 43 of 44 deliberately introduced bugs; the last one only reduces the number of our own copies.

**Results on the Tecra** (25 Dec 2026, HAL `09577a48d68268d2`; GTA III 640×480×16, 8 s of the same intro scene; the `texup=1` column is from the first version, `9ad9286cbc0e4e62`):

| | `texup=0` | `texup=1` | `texup=2` |
|---|---|---|---|
| Hitches (over 1.7 usual frames) | 19 | 1 | 0 |
| Average frame | 37.3 ms | 35.3 ms | 34.0 ms (the game is capped at 30 fps) |
| Longest frame | 83.6 ms | 71.2 ms | 46.0 ms |
| `DrawPrimitives2` per frame | 10.7 ms | 8.5 ms | 6.5 ms |
| Copies ours / original's | – | 142 / 4 | 143 / 0 |
| Waiting for the chip | – | 496 ms | 0 |
| Chip stalls, 60 s of the intro | not measured | 0 | 0 |

Later in the intro (the convoy on the bridge) the hitches kept coming back until 26 Dec 2026: one copy left to the original dragged the next ones along ([46](46-direct3d-plan.md) section 3g). After the fix the original makes 1 of 328 copies.

NFS3 1024×768×16 with `texup=2`: race start 27.8 ms, driving 25.6 ms (unchanged within noise). 3DMark 2000: 1662 points (also 1662 without the option).

**Default value** (user decision, 25 Dec 2026): `texup=2`. Comparison of ten 3DMark 2000 runs:

| | Without `texup` | `texup=2` |
|---|---|---|
| Score, `maxq=1` | 1662 (other options the same) | 1662, 1662 |
| Score, `maxq=0` | 1668 (all options off) | 1668, 1668 |
| Score, `maxq=2` | not measured | 1668 |
| 32MB Texture, `maxq=1` | 65.0–65.2 fps (4 runs) | 64.6 and 64.8 fps |

The other tests differ by at most 0.1 fps. It is not known whether 3DMark sends `TEXBLT` at all; if not, it measures only the cost in games that do not use the option.

## 5. What limits GTA III (640×480×16, `z16`, `maxq`, `opaque`)

| | Value |
|---|---|
| Frame | 39–43 ms (23–26 fps) |
| `DrawPrimitives2` | 12.7–12.9 ms, 52–117 calls |
| Rest of the game on the CPU | 26–30 ms |
| Vertices per frame | 32–39 thousand |
| Chip busy | 88–96%, but the queue is empty |

The game is limited by the CPU, unlike NFS3 (this holds for the first 42 s of the intro; measurements in the game itself: [46](46-direct3d-plan.md) section 3h). `opaque` found nothing to change here, so step 3b would give this game nothing and its cost must be close to zero
([44](44-nfs3-d3d-plan.md) section 4c).

## 6. Tools

- `python3 -I tools/tecra/gta3/gtarun.py NAME [-s SEC] [-o option=value]`: the game from start through the intro under `D3DHANG.EXE`; results in `work/results/gta3/`.
- `python3 -I tools/tecra/gta3/gtarun.py NAME -s 8 -p 3 -o texup=2`: frame times in the same intro scene instead of the stall watch; results in
  `work/results/nfs3/gta-NAME.udp`.
- `python3 -I tools/tecra/nfs3/dp2cost.py WITHOUT WITH`: cost of an option per `DrawPrimitives2` call from two such recordings.
- `python3 -I tools/tecra/gta3/hanglist.py`: breaks down the command lists captured during a stall.
