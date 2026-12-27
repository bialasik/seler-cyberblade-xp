# Direct3D: where the driver loses time, and a plan of fixes

26 December 2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · `new` HAL + original 6.50.6046 · [Polish version](../docs-pl/46-plan-direct3d.md)

**Status:** stages 1 (`kick`, section 3a), 2 (`texblt`, section 3b) and 3 (`alphazero`, section 3c) are done, tested on the Tecra and on by default. Stage 4 (`texopaque`, section 3d) is done and tested, but off by default because it changes the image slightly. Stage 5 (`maxq` with `Blt`, section 3e) is done and on by default. Stage 6 has been measured (sections 3f and 3i): our own triangle loop is dropped, because the original already runs close to the AGP write limit. The hitches from texture uploads in GTA III are fixed (section 3g). `maxq` counts frames instead of lists (section 3h). Reading palettes ahead was tested and rejected (section 3j). The next plan, from an analysis of 3DMark 2000 Helicopter High: [48](48-helicopter-plan.md).

**Conclusion.** Games fall into three groups, each held back by something different. The most time can be recovered where the CPU and the chip wait for each other: the
original starts the chip only after the whole frame has been built. In Carmageddon 2 this costs about 9 of 32 ms. In fill-limited games (Need for Speed III,
3DMark 2000) 3–9% is left without changing the image. The rules are general; none of them recognises a game.

## 1. What limits each game

| Program | Frame | Limited by | Time in the driver per frame |
| --- | --- | --- | --- |
| Need for Speed III, 1024×768×16, DirectX 5 | 34.2 ms at the start, 32.0 driving | chip, busy 99.5% | Flip 20.6–23.7 ms, `DrawPrimitives2` 1.8–2.9 |
| 3DMark 2000 Helicopter, three levels, DirectX 7 | 33 / 46 / 105 ms | chip, 99–100% | Flip 21 / 27 / 62, `DrawPrimitives2` 2.0 / 3.3 / 9.6 |
| 3DMark 2000 Adventure, three levels | 35 / 39 / 43 ms | chip; in High the CPU is close behind | Flip 25 / 18 / 9, `DrawPrimitives2` 1.4 / 3.1 / 5.6 |
| GTA III, 640×480×16, DirectX 8 | intro 34 ms (30 fps cap), 39–57 in heavier scenes; gameplay 50 on the road, 48 in the city (section 3h) | depends on the scene: CPU and chip are close to each other | `DrawPrimitives2` 6.5–7.1, 12.7 in heavier scenes |
| Carmageddon 2 Demo, 640×480×16, DirectX 5 | 31.6 ms | **waiting**: the chip works only 28% of the time | one `Blt` 9.6, five `Lock` 1.4, `DrawPrimitives2` 1.5 |
| Half-Life: Uplink, 640×480×16, DirectX 6 | median 14.0 ms (72 fps game cap) | game cap | usually about 1; nine small `Blt` in 6 s took 2–38 ms each |

NFS3 ran with the default settings, the others with `z16=1` and `maxq=1`. 3DMark was measured with its game tests only (`m2kgames.py`).

## 2. Points in the driver

| # | What the driver does | Where | Effect | Certainty |
| --- | --- | --- | --- | --- |
| 1 | A list starts only once it is closed, and only Flip, `Blt`, `Lock` or filling all 3 MB closes it. `DrawPrimitives2` can start a finished list when the chip is free, but none is finished during a frame | 0xB00BE8D0 (close), 0xB00BE9A4 (start), 0xB00F2140 | The chip idles while the CPU builds the frame. The first synchronisation then waits for all of its work | certain |
| 2 | `Blt` from system memory (a texture upload) drains the whole queue without checking whether the chip uses the target | 0xB00BBD90 | Stutter when DirectX 5–7 games load textures. `texup` covers only `TEXBLT` | certain for the code; that the small `Blt` calls in Half-Life are textures is probable |
| 3 | `Lock` with D3D active drains the whole queue whatever the surface | 0xB00B405E | Games that draw gauges into the back buffer wait for the chip every frame | certain |
| 4 | When blending, the chip reads and writes the target even where alpha is 0 | state set by the game | 3–4% of chip time in Helicopter | certain, measured |
| 5 | Blending stays on for opaque textures | state set by the game | 5–9% of chip time in NFS3, 0 in 3DMark | certain, [44](44-nfs3-d3d-plan.md) section 4b |
| 6 | `DrawPrimitives2` re-checks the whole state on every call and calls a function through a pointer for every triangle | 0xB00F2140, 0xB00E2AA0 | About 6–10 µs per call and 0.15–0.45 µs per triangle, including our options | rough figures (fitted to events) |
| 7 | `maxq` shortens the queue only after `Flip` | `trim_queue` in `hal/newhal.c` | Games that present with `Blt` (Half-Life) keep 3 lists queued, and the copy itself waits for the next frame: the image is 2–5 frames late. Fixed in stage 5 (section 3e) | certain |
| 8 | In a window, Clear and EndScene wait for the chip | [03](03-win98-driver-analysis.md) item 8 | The CPU and the chip do not work in parallel; the `e1` option removes this but is unfinished | certain |

## 3. Plan

| Stage | Change | Who benefits | Expected gain | Image |
| --- | --- | --- | --- | --- |
| 1 | The chip starts during the frame (`kick`) | games with a `Lock` or `Blt` every frame, CPU-limited games | measured: Carmageddon 2 35.0 → 25.7 ms (section 3a) | unchanged |
| 2 | `texup` for `Blt` as well | DirectX 5–7 games that load textures while running | measured: Half-Life 17.6 → 15.1 ms, with the flashlight 22.6 → 17.0 ms (section 3b) | unchanged |
| 3 | Alpha test > 0 when blending (`alphazero`) | games with smoke, trees, particles | measured: Helicopter −1.0 / −1.6 / −2.8 ms (about 3%, section 3c) | no change beyond chip noise |
| 4 | No blending for opaque textures (`texopaque`, step 3b of [44](44-nfs3-d3d-plan.md)) | NFS3 and similar | measured: NFS3 −1.3 to −2.4 ms at 16 bpp (5–9%), −4.8 ms at 32 bpp (10%, section 3d) | one colour step of difference |
| 5 | `maxq` also when presenting with `Blt` | Half-Life and similar | measured in `BLTLAG`: 126 → 51 ms when chip-limited, 51 → 27–34 ms when CPU-limited; same fps (section 3e) | unchanged |
| 6 | Cheaper `DrawPrimitives2`: measure first, then decide | GTA III, Half-Life | our own triangle loop is dropped (section 3i); so is reading palettes ahead, which gains about 0.4% (section 3j) | unchanged |

Stages 1 and 2 can be deployed together, since both need a Windows restart. 3DMark gains mainly from stage 3: about 3–4% in Helicopter and almost nothing in Adventure.

Point 3 has no stage of its own: after stage 1 a `Lock` has much less to wait for, and skipping the wait would be unsafe. Point 8 (windows) is also left for later, because
none of the measured games draws in a window and `e1` still needs tests with switching to DOS ([06](06-new-hal-mode.md)).

### Stage 1: the chip starts during the frame

- After each `DrawPrimitives2`: when the ring holds no closed lists, the current list has at least N bytes and the chip is free, close it and start it with the
  original's functions. The original does the same when a buffer fills up, so chip state carries over between lists (certain from the code).
- **Do not start while an image change is pending** (0x2120 bit 2 = 0): the original's start can then wait for the screen refresh.
- **Settle `texup` first,** then close the list, because its journal assigns textures to a list number.
- **Cost:** in a chip-limited game the queue is not empty, so the check ends after comparing two words in RAM. Read registers only above the threshold. One start costs
  about 7 µs in the chip and 10 µs of CPU. Pick the threshold by measuring 1, 4 and 16 KB.
- **Model** (recorded events, chip work spread by command length): waiting drops from about 11 to about 2 ms per frame, and the threshold hardly matters.
  Stage 2 without stage 1 gives nothing in Carmageddon 2, because the wait moves from `Blt` to `Lock`.

### Stage 2: `texup` for `Blt`

- Copy only a plain upload ourselves: source in system memory, target a texture in video memory, same format and size, no colour key. The original handles the rest.
- The safety rules already exist in `hal/texup.c`: whether the target is in use, in which list, and whether the running list has a 2D operation after a triangle.
- Today every `Blt` invalidates the `texup` journal, so this stage also helps games that mix `Blt` and `TEXBLT`.
- `Lock` on a texture is left for later: the program then writes to video memory whenever it likes, which can hang the chip while it is working ([07](07-opengl.md), cause B).

### Stage 3: alpha test > 0

- Conditions: `SRCALPHA` blending with `INVSRCALPHA` or `ONE`, alpha test turned off by the game, Z writes and stencil off. A pixel with alpha 0 then changes nothing,
  whatever the texture, so its contents need not be known.
- Insertion into the command stream and automatic switching off already exist in `hal/dp2.c` (the `opaque` option). The states and a separate benefit counter have to be added.

| 3DMark frame | Today | With alpha test | Pixels differing from the reference (unchanged repeat) |
| --- | --- | --- | --- |
| Helicopter Low | 30.46 ms | 29.57 ms | 80 (111) |
| Helicopter Medium | 49.02 ms | 46.98 ms | 206 (232) |
| Helicopter High | 125.69 ms | 120.13 ms | 498 (400) |
| Adventure Low | 40.95 ms | 40.77 ms | 61 (85) |
| Adventure Medium | 45.27 ms | 45.11 ms | 310 (245) |

For Helicopter High the count is against the repeat. NFS3 turns the alpha test on itself, so it gains nothing here.

### Stage 6: measure first

Part of the `DrawPrimitives2` cost is simply writing the list to AGP memory (588 MB/s), which our own code cannot remove. In Helicopter High that is about 4 of 9.6 ms.
Before writing anything, replay the same GTA III calls on the Tecra through the original and through a trial loop. If the loop is not at least 30% faster, the stage is dropped.

## 3a. Stage 1 results (26 December 2026)

The `kick` option in the `[new]` section of `HAL.INI`, on by default; `kick=0` restores the original behaviour. Code: `hal/kick.c`, test on the Mac: `hal/tests/kicktest.c`.

| Program | Without the option | With the option |
| --- | --- | --- |
| Carmageddon 2, `z16=1 maxq=1`, 226 `DrawPrimitives2` calls per frame in both | 35.0 ms | **25.7 ms** |
| Carmageddon 2, default settings (different scenes: 252 and 194 calls) | 44.2 ms | 26.7 ms |
| `D3DBENCH`, full screen: tests with `Lock` (`bblock`, `texfree`, `upload`, `texlock`) | 5.5 / 8.8 / 14.4 / 8.8 ms | 4.5 / 7.5 / 13.2 / 8.3 ms |
| `D3DBENCH`, windowed | | 2–10% shorter in 15 of 20 tests, none slower |
| GTA III, intro | 34.8 ms | 34.7 ms |
| Need for Speed III, race start | 27.6 ms | 27.6 ms |
| 3DMark 2000, six game tests | | differences up to 0.3% |
| Half-Life: Uplink | 17.64 ms | 17.65 ms |

Opponents in Carmageddon 2 are random, so scenes differ and only runs with a similar number of calls can be compared. The texture `Blt` there waits 0.5 instead of 9.7 ms per frame.

- **A gate that was not in the plan.** The first version started lists in every game and lengthened `Flip` in GTA III from 3.3 to 6.2 ms: `maxq=1` makes it wait for the list
  already started, and the game had nothing to gain, because it does not wait for the chip during a frame. The option therefore sleeps until, in at least 4 of 8 frames, `Lock`, `Blt` or the
  end of a windowed scene waits for the chip for at least 0.3 ms. It goes back to sleep when such synchronisations become rarer.
- **Starting lists:** when a list has at least 256 bytes, at most every 0.5 ms (`kickb`, `kickus`). With an interval of 0.3 / 1 / 3 ms the wait in `Blt` is 0.5 / 0.85 / 1.3 ms per frame,
  and one start costs 10–11 µs of CPU.
- **It does not start** while the program holds a locked surface, an image change is pending, DOS owns the screen, or a state block is being recorded or full-scene antialiasing is on (the original
  then holds the list until the end of the scene).
- **After Flip and `Blt`** a finished list starts at once if the chip is free, even while the gate sleeps.
- **Image:** 20 `D3DBENCH` tests, full screen and windowed, are byte-identical; `W2DTEST` found 0 wrong pixels.
- **Stability:** 60 s of the GTA III intro under `D3DHANG.EXE` with 0 stalls (still without the gate, so with starts in every frame); `GDISTRES` with windowed `D3DBENCH` for 89 s,
  0 wrong pixels; in Carmageddon 2 driving, switching to the desktop and back.
- **Switching to full-screen DOS:** tested later for all stages (section 3k).
- **Half-Life** has small `Blt` calls in only about 40% of frames, so the gate sleeps. Stage 2 removed those waits (2.9 ms per frame on average, section 3b).

## 3b. Stage 2 results (26 December 2026)

The `texblt` option in the `[new]` section of `HAL.INI`, on by default; `texblt=0` restores the original behaviour. It works only together with `texup`. Code: `hal/texblt.c`,
test on the Mac: `hal/tests/texuptest.c`.

| Program | Without the option | With the option |
| --- | --- | --- |
| Half-Life: Uplink, start of the game | 17.6 ms (56.7 fps) | **15.1 ms (66.3 fps)** |
| of which frames that upload textures, average | 42.6 ms | **24.3 ms** |
| Half-Life with the flashlight (uploads in almost every frame) | 22.6 ms (44.2 fps) | **17.0 ms (58.7 fps)** |
| `BLTTEX t`, three 128×128 textures in the middle of a frame (without uploads: 38.77 ms) | 43.56 ms | 39.55 ms |
| Carmageddon 2, `Blt` per frame | 0.31 ms | 0.32 ms |
| GTA III, Need for Speed III | 34.8 / 27.6 ms | unchanged |
| 3DMark 2000, six game tests | | differences up to 0.3% |

- **"Do not wait for a free texture" was not enough:** in Half-Life the previous frame is always still using the light texture. When the texture is free, we copy it in place.
  When it is in use and the game uploads all of it, the new content goes elsewhere: to 256 KB of video memory that nobody uses under Direct3D (the `.drv` queue), or back to
  its own memory. The driver changes the address in the texture description. Lists already written read the old content, later ones the new.
- **Going home:** before `Lock`, an ordinary `Blt`, a colour key change or destruction of the surface, the texture returns to its own memory from a copy in RAM.
- **Clip list:** Half-Life passes a list with one rectangle equal to the target with every `Blt` (`IsClipped=1`, `dwRectCnt=1`). The first version rejected every such `Blt` and gave nothing in this game.
- **Copying to video memory slows down while the chip draws:** 32 KB takes 0.24–3.3 ms in Half-Life. This is the remaining cost, 0.4 ms per frame without the flashlight.
- **Image:** 20 `D3DBENCH` tests, full screen and windowed, are byte-identical; `W2DTEST` found 0 wrong pixels. `BLTTEX` (a random game that checks colours): 6 runs, about 100,000 uploads,
  477 checked frames, 0 errors.
- **Stability:** under `D3DHANG.EXE`, 50 s of walking with the flashlight in Half-Life and 55 s of the GTA III intro, 0 stalls; windowed `BLTTEX` with `GDISTRES` for 65 s, 0 wrong pixels;
  in Carmageddon 2 driving, switching to the desktop and back.
- **Switching to full-screen DOS:** tested later for all stages (section 3k).
- **The dashed lines on Half-Life walls are not caused by the option (certain).** Up close, vertical, bright, dashed lines one pixel wide sometimes appear at equal distances. The same view, loaded
  from a saved game, has them in the same places with `kick`, `texblt`, `opaque`, `texup`, `z16`, `guard` and `maxq` all set to 0. Probable cause: the game draws a wall twice (texture, then light), and where
  Z changes by one step the second pass fails the Z test.

## 3c. Stage 3 results (26 December 2026)

The `alphazero` option in the `[new]` section of `HAL.INI`, on by default; `alphazero=0` turns it off. Code: `hal/dp2.c` (`dp2_blend`), test on the Mac: `hal/tests/dp2test.c`.

| Program | Without the option | With the option |
| --- | --- | --- |
| 3DMark 2000 Helicopter, three levels | 33.04 / 45.73 / 105.09 ms | **32.02 / 44.13 / 102.30 ms** (−3.1 / −3.5 / −2.7%) |
| 3DMark 2000 Adventure, three levels | 35.45 / 38.73 / 43.44 ms | 35.41 / 38.72 / 43.44 ms |
| `ALPHA0 t`, layers with a fully transparent texture | 25.9 ms | 19.7 ms |
| `ALPHA0 t`, half of the texture transparent | 25.9 ms | 23.8 ms |
| GTA III, Carmageddon 2 | | unchanged, the option sleeps for 92–93% of the calls |
| Need for Speed III, Half-Life | 27.6 / 15.1 ms | unchanged: NFS3 turns the alpha test on itself, in Half-Life the option found nothing to change |

The full default set of 3DMark 2000 with stages 1–3 and `maxq=1`: **1685 points** (before stage 1: 1662). Version v0.2.4 with default settings (`maxq=2`) and `z16=1`: **1692 points** (26 December 2026, v0.2.3: 1668), v0.2.5: 1693, v0.2.6: 1689.

- **Conditions:** `SRCALPHA` blending with `INVSRCALPHA` or `ONE`, a texture, no alpha test from the game, and Z writes, stencil and edge antialiasing off. Three states go in before the triangles
  (reference 0, function `GREATER`, enable), and the game's values come back after them.
- **The chip writes Z even with `ZENABLE=0`** if Z writes are on (certain, `ALPHA0`; [08](08-3d-registers.md)). The condition is therefore Z writes off, not the Z test off.
- **Sleeping, shared with `opaque`:** the options sleep when the corrected triangles cover too few pixels, and from now on also when the chip finishes before the CPU in more than half of the frames.
  Less work for the chip then gives nothing, while checking costs CPU time. `[new] gate=0` turns sleeping off, for tests only.
- **CPU cost:** the first version computed the area of every triangle and cost 2.7 ms per frame in Helicopter High. It is now estimated from at most eight triangles per command: for 220 triangles
  41.0 → 2.8 thousand cycles. The HAL's `memcpy` copies 4 bytes at a time instead of one;
  in NFS3 this makes no visible difference (`DrawPrimitives2` 2.11 → 2.10 ms per frame). The 3DMark frame times in the table come from the first version.
- **Image:** `ALPHA0` draws the same random frames with and without the option: 25 different pixels in 140 frames, against 31 between two drawings without it, so this is chip noise. Differences in the Z buffer
  are at noise level too. 20 `D3DBENCH` tests, full screen and windowed, are byte-identical; `W2DTEST` found 0 wrong pixels in 45 frames.
- **Tests on the Mac:** 200,000 random command streams without an error, all 13 deliberately introduced bugs detected.
- **Stability:** under `D3DHANG.EXE`, with the option always active (`gate=0`), 55 s of the GTA III intro and 30 s of walking with the flashlight in Half-Life, 0 stalls.
- **Switching to full-screen DOS:** tested later for all stages (section 3k).

## 3d. Stage 4 results (26 December 2026)

The `texopaque` option in the `[new]` section of `HAL.INI`, off by default because it changes the image slightly; `texopaque=1` turns it on. Code: `hal/texalpha.c` (which textures
are opaque), `hal/dp2.c` (`DP2_TEX`), tests on the Mac: `hal/tests/dp2test.c` and `texuptest.c`.

| Program | Without the option | With the option |
| --- | --- | --- |
| Need for Speed III 1024×768×16, start (3 runs each) | 28.1 ms (27.6–28.7) | **25.7 ms** (25.5–26.1; −9%) |
| the same, driving | 27.2 ms | **25.9 ms** (−5%) |
| Need for Speed III 1024×768×32, start / driving | 47.4 / 46.6 ms | **42.6 / 41.8 ms** (−10%) |
| `ALPHA0 ot`, layers with an opaque 1555 / 8888 texture | 23.5 / 24.2 ms | 16.4 / 16.7 ms |
| `ALPHA0 ot`, a 4444 texture with transparent texels | 25.8 ms | 25.8 ms |
| 3DMark 2000, six game tests | 32.0 / 44.1 / 102.3 / 35.4 / 38.7 / 43.4 ms | 32.0 / 44.1 / 102.0 / 35.4 / 38.7 / 43.5 ms: not one such texture |
| GTA III, Half-Life, Carmageddon 2 | 34.8 / 15.1 / 23.5–25.7 ms | 34.7 / 15.2 / 24.8 ms, the option sleeps for 93–95% of the frames |

- **How the HAL knows that a texture is opaque:** it reads the alpha in system memory when the game uploads the texture with `Blt` or `TEXBLT`, and stores the result under the address of each
  level. `Lock`, a colour fill, a copy inside card memory and destroying the surface discard the result, and blending then stays on. Textures that the game writes straight into card memory
  (`Lock`) therefore gain nothing. Formats without alpha are opaque by definition.
- **Drawing conditions:** `SRCALPHA` with `INVSRCALPHA`, alpha 255 in all vertices, pixel alpha taken from the texture, the vertices or their product, no second texture, colour key or border (`BORDER`).
- **CPU cost** (measured on the Tecra): 0.1 µs per call with any other texture, 1–4 µs per call of up to 34 triangles with an opaque one, 10 µs for 220. Checking 128 KB of texture takes
  0.3–0.4 ms, at most about 1% of the CPU while a game runs; the HAL stops checking textures that are uploaded over and over and never drawn this way.
- **Image:** `ALPHA0 o` replaces textures during the frame in nine ways. In 240 random frames 0.9% of the pixels changed by one colour step, and 215 pixels by more, against 316 between two
  drawings without the option. The reason for the difference: the chip's filter lowers alpha 255 to 253 ([08](08-3d-registers.md)), so with blending a little of the background shows through an “opaque” texture. In NFS3 two
  races with and without the option differ along edges as much as two races without it, and in the clouds by 1–2 steps.
- **With the option off:** 40 `D3DBENCH` images (full screen and windowed) are byte-identical to the previous driver, `BLTTEX` found 0 wrong fields among 169,000 drawn.
- **Tests on the Mac:** 200,000 random command streams without an error, all 22 deliberately introduced bugs detected.
- **Stability:** under `D3DHANG.EXE`, with the option always active (`gate=0`), 55 s of the GTA III intro and 30 s of walking with the flashlight in Half-Life, 0 stalls.
- **Noticed along the way, to be checked:** one `ALPHA0 o` frame (seed 2, frame 24) has two versions that differ by 245 pixels, depending on where the textures sit in card memory. The same happens with
  every Direct3D option from this document turned off, so the cause lies in the chip, the original driver or the test itself.
- **Switching to full-screen DOS:** tested later for all stages (section 3k).

## 3e. Stage 5 results (26 December 2026)

The `maxq` option (default 2) now also works in full-screen games that present frames with `Blt`. It needs `kick=1`. Code: `kick_present` in `hal/kick.c` and `blt_presents` in `hal/newhal.c`,
test on the Mac: `hal/tests/kicktest.c`.

**The cause of the latency** is not the one the plan assumed (certain, measured). The original closes the frame's list before the copy to the screen, so the copy itself lands at the start of the next frame's list. The image
waits until the game has built the next frame, even if the chip finished long ago, and three more frames fit in the queue.

`BLTLAG.EXE`, 640×480×16, time from the start of a frame until it appears on the screen:

| Chip / CPU work per frame | `maxq=0` | `maxq=1` | `maxq=2` | Frame time (0 / 1 / 2) |
| --- | --- | --- | --- | --- |
| 25 / 3 ms | 126 ms (5 frames) | **51 ms** (2) | 76 ms (3) | 25.2 / 25.2 / 25.2 ms |
| 12 / 3 ms | 60 ms (5) | **24 ms** (2) | 36 ms (3) | 12.0 / 12.0 / 12.0 ms |
| 2 / 25 ms | 51 ms (2) | **27 ms** (1) | 27 ms (1) | 25.2 / 25.2 / 25.2 ms |
| 12 / 25 ms | 51 ms (2) | **34 ms** (1.3) | 34 ms (1.3) | 25.2 / 25.3 / 25.2 ms |
| 12 / 12 ms, CPU random 0–24 ms | 34 ms | **24 ms** | 26 ms | 14.6 / 15.5 / 14.8 ms |
| 25 / 25 ms, CPU random 0–50 ms | 98 ms | **49 ms** | 61 ms | 27.8 / 29.1 / 28.0 ms |

- **Cost:** none with even frames. With very uneven frames and a balanced load `maxq=1` makes the frame 5–6% longer and `maxq=2` 1–2%, as with Flip ([44](44-nfs3-d3d-plan.md) section 3a).
- **Half-Life** (the only measured game that presents with `Blt`): 15.0 ms per frame with `maxq=0` and 15.0–15.1 with `maxq=1`. The copy starts 7.6 ms after the `Blt` on average; before, it started only with the next frame,
  at least 15 ms after it. The on-screen latency in the game itself was not measured.
- **How it works:** the copy stays at the start of the open list, and `kick` starts that list as soon as the chip is idle, even while its gate is asleep. At the `Blt`, older lists are started until
  `maxq` − 1 remain; the rest of a frame whose beginning the chip already has counts together with that beginning. A copy from card memory to at least half of the screen counts as the end of a frame.
- **The first version was worse:** it closed a separate list with just the copy. The original starts a finished list after the previous one has been transferred and then busy-waits until the chip has drawn the rest, so
  CPU-limited frames took 0.5–1.6 ms longer.
- **Clipper:** when a game presents through a Clipper, DirectDraw waits before every copy until the chip has finished what it was already given. An early start made this wait longer (25.5 → 37 ms with a balanced
  load), so the HAL leaves such a `Blt` as in the original: 2 frames of latency, frame time unchanged.
- **Games with Flip are unchanged:** Need for Speed III (start) matches the state before this stage second by second, 26.3 → 24.4 ms. The race start has two variants about 1 ms apart (the opponents are random), so single runs must be repeated.
- **Image:** 40 `D3DBENCH` images byte-identical, `BLTTEX` 0 wrong fields among 173,000 drawn, `ALPHA0` at the level of chip noise.
- **Tests on the Mac:** 2000 random games presenting with `Blt` without an error, all 12 deliberately introduced bugs detected. The simulation does not cover the Clipper case; `BLTLAG c` checks it.
- **Stability:** under `D3DHANG.EXE` 30 s of walking with the flashlight in Half-Life (the version before the Clipper fix, which the game does not use) and 40 s of the GTA III intro, 0 stalls.
- **3DMark 2000** (it presents with Flip) was checked later and is unchanged (section 3g). Switching to full-screen DOS was also tested later (section 3k).

## 3f. Measurement for stage 6 (26 December 2026)

GTA III 640×480×16, `gtarun.py`, the settings used on the Tecra (`maxq=1`, all options on). Both parts are the intro: its first 42 s and the next 20 s (the convoy on the bridge).

**Correction (26 December 2026):** the second part used to be described here as "gameplay, the character standing still". That was concluded without checking the screen, and it was wrong: screenshots from the 51st and the 75th second still show the film. Real gameplay is measured in section 3h.

| | Intro, 0–42 s | Intro, bridge |
| --- | --- | --- |
| Average frame | 36.4 ms (the game's 30 fps limit) | **57.2 ms** (17.5 fps) |
| Frames in which `Flip` does not wait for the chip | 77% | **22%** |
| `DrawPrimitives2` in those frames | 4.1 of 35.0 ms (12%) | 11.7 of 59.5 ms (20%) |
| `DrawPrimitives2` per frame: calls, commands | 22, 56 KB | 240, 108 KB |

- **On the bridge `Flip` usually waits for the chip** (certain). This does not mean that the chip itself is the limit: with `maxq=1` our own queue counter caused part of that wait (section 3h).
- **Hitches of about 50 ms (certain):** in 15 of 356 frames `texup` leaves a texture copy to the original, which stops the whole chip. These frames take 114 ms on average, and 13 of them fall within 3 seconds.
  The first explanation, that the game replaces textures in use, was wrong: these are new textures, and our own `texup` was at fault (section 3g).
- **Cost of drawing:** about 60 ns per byte of commands in GTA III, or about 0.4 µs per triangle of an indexed list, with a fixed cost per call close to zero (fitted to events). In Half-Life 6 µs per call and 40 ns per byte.
- **Our options:** 3 µs per call, about 0.7 ms per frame in the bridge scene (compared with everything except `guard` turned off).
- **What our own triangle loop would give:** if it halved `DrawPrimitives2`, a CPU-limited frame would be about 6 ms (10%) shorter, but only 22% of the frames are like that, so the average gain is about 2% (estimate).
  No trial loop was measured. It would mean replacing the largest function of the original.

**Conclusion:** our own loop is postponed. First the hitches from texture uploads (section 3g), then record a frame from the game and find out where the chip's time goes (section 3h).

## 3g. Hitches from texture uploads in GTA III (26 December 2026)

**Cause (certain): a chain in `texup`.** A copy left to the original changes the list in the middle of the stream. `tu_done` could not tell what was in which list, so it assumed that the new one used all of video memory. The copy in the
next frame therefore also counted as "in use", went to the original, changed the list again, and so on for as long as the game uploaded something every frame. One event at the start was enough.

**Fix (`split` in `hal/texup.c`):** after such a change the new list can only use what the previous one had since its beginning: textures set earlier and those from the stream. The records of the old list therefore move to the new one.
If tracking was lost within that stream, the old cautious rule stays. Second fix: `texup` remembers 64 palette changes per stream instead of 8. GTA III sends a palette with every texture, so after the ninth the rest went to the original.

GTA III 640×480×16, 20 s of the intro on the bridge, settings as in section 3f:

| | Before | After |
| --- | --- | --- |
| Copies left to the original | 168 of 325 | 1 of 328 |
| Frames with a `DrawPrimitives2` longer than 10 ms | 17 | 4 |
| Total of those waits | 828 ms | 126 ms |
| Frames longer than 100 ms | 15 | 2 |
| Average frame | 57.2 ms | 56.0 ms |

- **What is left:** 2–4 waits of 17–42 ms in 20 s. In the cases checked, the game creates a texture in memory it has just freed while the chip is still drawing from it. Moving the texture as `texblt` does would remove this; at this rate it is not worth it.
- **State blocks** (`STATESET`) still mean "the list uses everything" (certain from the code). None of the measured games showed this.
- **Tests on the Mac:** 9000 random games without a wrong texture. A game with a new texture every frame and tracking lost once per 100 frames: 300 of 300 copies left to the original before the fix, 5 after it. All 10 deliberately introduced bugs were caught.
- **Stability:** 55 s of the GTA III intro under `D3DHANG.EXE`, 0 stalls.
- **Image:** 40 `D3DBENCH` images identical to the byte, `BLTTEX` 0 wrong fields. `ALPHA0` at the chip's noise level (checked before the palette limit was changed).
- **Other games unchanged:** Half-Life 15.1 ms, Need for Speed III 25.9 ms (both before the palette limit was changed), Carmageddon 2 21.4 ms, the six 3DMark 2000 game tests within 0.2% (this run also covers stage 5).

## 3h. A GTA III frame, and a queue counted in frames (26 December 2026)

`gtarun.py -g` skips the intro and walks to the edge of the city, so this is the real game (every run takes a screenshot). 640×480×16, the settings used on the Tecra.

**Bug (certain): `maxq` counted lists, not frames.** The original also closes a list in the middle of a frame, when less than about 512 KB of the 3 MB buffer is left. A frame in the city has 2.6 MB of commands, so it splits into a large part and a tail of about 6 KB. With `maxq=1`,
`Flip` started the tail at once, and before that it waited for the chip to draw the whole large part. The CPU and the chip worked one after the other instead of in parallel. With the default `maxq=2` one list was allowed to wait, so with two lists per frame the bug did not show.

**Fix (`kick_end` and `kick_trim` in `hal/kick.c`):** after `Flip`, and after a `Blt` to the screen, the driver counts how many lists the frame was split into. It waits only until the first list of the oldest allowed frame starts.

| GTA III at the edge of the city | Before, `maxq=1` | Before, `maxq=2` | After, `maxq=1` | After, `maxq=2` |
| --- | --- | --- | --- | --- |
| Average frame | **72.6 ms** (13.8 fps) | 48.2 ms (20.7 fps) | **51.6 ms** (19.4 fps) | 51.8 ms (19.3 fps) |
| Wait in `Flip` | 31 ms | 0 | 0 | 0 |
| Chip busy | 53% | 78% | 76% | 74% |
| Commands per frame | 134 KB | 147 KB | 159 KB | 156 KB |

The spots differ by a few steps and the scenes after the fix are heavier, so only the "after" columns are strictly comparable.

**Where the chip's time goes.** A frame from the road (`gtarun.py -c`, 16,551 triangles, 503 thousand list words, 2.7 million pixels, or nine screens) replayed in variants by `framerun.py`:

| Variant | Chip time |
| --- | --- |
| whole frame | 41.3 ms |
| 1×1 scissor (list and triangles only) | 12.4 ms |
| without blended triangles | 21.3 ms |
| without textures | 31.7 ms |
| without blending (same triangles) | 37.8 ms |
| rotated vertices (shorter list) | 41.0 ms |

- **Most of it is pixels,** about 29 of 41 ms, at a rate close to the measured maximum of the chip with a Z buffer.
- **The blending is needed:** the palettes of almost all blended textures contain transparency, so `texopaque` would gain nothing here.
- **Palettes:** 334 uploads of 6.8 µs, about 2.3 ms per frame. Only 5% repeat the previous one, so skipping repeats gains nothing.
- **Conclusion:** there is no cheap gain on the chip side here.

**Back to stage 6.** In the city `Flip` does not wait, so the CPU limits the frame: the game takes 35 ms and `DrawPrimitives2` 15.8 ms (31%). I estimated that our own loop twice as fast as the original would give about 15% here. The trial and the profile in section 3i showed that this is wrong: the loop is only a third of those 15.8 ms and cannot be made clearly faster.

**Checked after the fix:**
- **Tests on the Mac:** 6000 random games with frames of 1–3 lists; all 11 deliberately introduced bugs were caught.
- **Texture uploads in the real game** (section 3g measured only the intro): 31 copies in two runs of 6 s, all made by us, the longest wait 1.3 ms.
- **Stability:** GTA III 75 s under `D3DHANG.EXE`, including the road and the city, 0 stalls.
- **Image:** 40 `D3DBENCH` images identical to the byte, `BLTTEX` 0 wrong fields.
- **Unchanged:** the latencies in `BLTLAG`, Half-Life 15.1 and 15.6 ms, Need for Speed III 25.6 ms, Carmageddon 2 27.9 ms at 223 drawing calls (on the line of the earlier runs), 3DMark 2000: six game tests without a regression, the heaviest slightly faster (Helicopter High 9.78 → 10.07 fps, Adventure High 23.02 → 23.18).
- **Switching to the desktop:** Need for Speed III comes back from the desktop correctly, both from the race and from the pause screen. The Tecra hung once while restoring this game, when a mistake in the order of the measurements had three games running at once and Carmageddon 2 had crashed. The cause is not established; with one game it did not happen again (three tries). Not tested: full-screen DOS with a windowed game.

## 3i. A trial triangle loop and a CPU profile (26 December 2026)

**Conclusion: our own triangle loop is dropped.** The original writes triangles almost as fast as AGP memory accepts them. The condition set for stage 6 (at least 30% faster) is not met.

**Trial.** `TRIBENCH.EXE` runs the same draws from recorded frames (`mktri.py`) through the original routine (0xB00F8F20) and through our loop (`tools/tecra/bench/tri.c`). The words go into an unused list buffer, and the chip gets nothing. Our loop
produces a list that matches the recording word for word: 41,789 triangles from GTA III, Need for Speed III and 3DMark 2000. In the test with random vertices, 84 of 576 format combinations differ from the original, the first one without Z and without a texture; the reason was not investigated.

| City frame, 19,513 triangles | Vertices in the cache | Vertices not in the cache |
| --- | --- | --- |
| Original | **3.3 ms** | 9.2 ms |
| Our loop, plain | 4.3 ms | 7.3 ms |
| Our loop, vertices prefetched in blocks | 4.5 ms | 6.3 ms |
| Our loop, rotated vertices (list 14% shorter) | 3.3 ms | 7.5 ms |
| Only writing that many words to AGP, no other work | 3.0 ms | 3.0 ms |

The game is closer to the first column, because `guard` reads all the vertices just before the loop.

**CPU profile.** `EIPPROF.EXE` records every 1 ms where the game's main thread is (`gtarun.py -g -p 0 -s 15 -e`, summarised by `eipmap.py`). GTA III at the edge of the city, 11,855 samples, milliseconds scaled from a 51.6 ms frame:

| Where | Share | Approx. ms per frame |
| --- | --- | --- |
| `D3D8.DLL`: vertex transformation, already using SSE | 38.6% | 19.9 |
| The game | 24.2% | 12.5 |
| Original HAL | 22.7% | 11.7 |
| – of which the triangle loop, including vertex writes | 10.7% | 5.5 |
| – of which just copying palettes (a single `rep movsl` instruction) | **6.0%** | **3.1** |
| Our HAL | 6.9% | 3.5 |
| – of which `guard` | 3.3% | 1.7 |
| Sound, system, DirectDraw | 7.8% | 4.0 |

- **Palettes (certain):** the original sends the whole 256-entry palette on almost every texture change. The recorded city frame has about 575 palettes. Each one sits in its own place in memory, so the CPU waits for memory on every cache line.
- **What can be recovered (measured outside the game):** a palette that is not in the cache costs 7.1 µs; fetching the whole palette first (`prefetchnta`) brings that down to 3.4 µs, including the fetch. This holds for palettes lying one after another; in the game it gained almost nothing (section 3j). The image does not change. The recorded frames of Need for Speed III and 3DMark 2000 contain no palettes.
- **`guard`:** most of its time is probably spent waiting for vertices from memory. Prefetching probably gains nothing (section 3j).

## 3j. Reading palettes ahead: rejected (26 December 2026)

**Conclusion: in GTA III it saves 0.18 ± 0.09 ms per frame, about 0.4%, not the estimated 2–3%. The option did not go into the HAL.**

**Trial.** Before the HAL handed a `DrawPrimitives2` stream to the original, it read one word from every cache line of the palettes that the stream sets. Neither the commands nor the lists change, so the image stays the same.

**Outside the game it looked good.** `TRIBENCH.EXE` (with the argument `-` it measures only palettes) runs whole streams: palettes in random order, first a read of the vertices as in `guard`, then palettes and triangles in turn (900 bytes of vertices per palette, roughly as at the edge of the city in GTA III). Time per palette including all the rest, in µs:

| Palettes in the stream | 1 | 4 | 16 | 48 | 96 | 160 | 256 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Original | 10.0 | 9.8 | 10.1 | 10.1 | 10.3 | 10.9 | 12.6 |
| `prefetcht0` | 9.5 | 9.3 | 9.7 | 9.8 | 10.0 | 10.9 | 12.7 |
| `prefetcht0` after a read from every page | 6.9 | 7.0 | 7.7 | 7.8 | 8.2 | 10.7 | 13.8 |
| Plain read of every line | 6.7 | 6.5 | 7.4 | 7.5 | 8.1 | 11.0 | 14.2 |

The Pentium III skips `prefetch` when the page is not in the TLB (likely: after one read from each page the same instruction starts to work). This matters for any later trial with `prefetch`.

**In the game.** GTA III at the edge of the city, two runs of 24 s. Two separate runs, with and without the option, cannot be compared, because the street traffic is random (77 and 139 calls per frame). The option was therefore switched every 100–250 ms within a single run, and the call times were adjusted with a regression on command bytes and vertices.

| | Difference with the option |
| --- | --- |
| First run, 363 frames | −0.20 ± 0.13 ms per frame |
| Second run, 284 frames | −0.18 ± 0.12 ms per frame |
| Together | **−0.18 ± 0.09 ms** out of about 50 ms |

- **Why so little (likely):** in the game, just reading about 300 palettes took 1.0–1.1 ms, about 3.3 µs per palette. Meanwhile the chip reads the list and textures from the same memory, so the CPU reads take longer than in the trial and use up nearly the whole gain.
- **What follows:** the 6% of the frame spent copying palettes (section 3i) is mostly busy memory. It cannot be recovered without sending fewer palettes, and the same palette as the previous one occurs in only 2% of cases.
- **`guard`:** for the same reason, fetching vertices ahead probably gains nothing either (not tested).

## 3k. Switching to full-screen DOS (26 December 2026)

Tested on the Tecra with all options on (`kick`, `texblt`, `texup`, `alphazero`, `opaque`, `texopaque`, `maxq=1`): neither the chip nor Windows hung, and the program keeps drawing correctly after coming back. Two small picture flaws around the switch are the same with the original driver.

**Test.** `tools/tecra/dosswitch.py` starts `BLTTEX.EXE` with the option `l` (textures uploaded in the middle of the frame, every sixth frame and the first four after coming back are checked) and meanwhile opens the full-screen DOS program `FSDOS.COM`, in text mode or in mode 13h with continuous writes to VGA memory. Afterwards `BLTTEX` restores its lost surfaces, as a game does, and keeps drawing.

| Driver | Switches, windowed | Switches, full screen | Hangs | Picture errors after coming back |
| --- | --- | --- | --- | --- |
| Ours | 34 | 17 | 0 | 0 from the second frame on |
| Original (`mode=orig`) | 21 | 11 | 0 | 0 from the second frame on |

- **An unfinished frame just before the switch (certain, the same in the original):** before DOS gets the screen, Windows hands it the VGA memory for 20–700 ms (G+0x56 bit 10). `DrawPrimitives2` and `Blt` of the original then return success but draw nothing. In 7 switches this hit 2 checked frames with our driver and 2 with the original. A texture upload made at that moment is lost too, but right afterwards the game loses all its surfaces anyway.
- **A black first frame after coming back in full screen (certain, the same in the original):** 9 of 10 checked returns with our driver and 6 of 6 with the original. From the second frame on the picture is right, and it does not happen in a window. Calling `SetRenderTarget` again after restoring the surfaces does not help; the cause is unknown.
- **The time to come back** is the same with both drivers: about 0.05 s in a window, 1.8 or 3.2 s in full screen, counted from the moment DOS gives up the screen.
- **Not tested:** a real game instead of the test program, and the option `e1` ([06](06-new-hal-mode.md)), off by default.

## 4. Verification

- **Tests on the Mac** (`make -C hal test`): a simulated list ring for stage 1, the same random streams as for `opaque` in stage 3.
- **On the Tecra after each stage:** Carmageddon 2, GTA III, NFS3, Half-Life and both 3DMark game tests, with and without the option. Also screenshots, and switching to the desktop and back.
- **Hangs:** stages 1 and 2 change concurrency, so 60 s of the GTA III intro under `D3DHANG.EXE` and the `GDISTRES` loop must pass without a stall.
- **Criterion:** no game slows down beyond the spread between runs, and the gain is within one third of the table. Only then can an option become the default.

## 5. Tested and rejected

Variants of 3DMark and NFS3 frames replayed in `FRAMEBENCH`:

| Idea | Result |
| --- | --- |
| Cutting empty parts of textures (trees, smoke) out of triangles | Helicopter Medium 49.0 → 48.8–54.9 ms, NFS3 from −0.5 to +4.0 ms. The new edges cost more than the pixels saved |
| Drawing front to back | at most about 2 ms in the 3DMark scenes, and it would mean changing the game's order |
| Turning off trilinear filtering, dithering, fog | 0 ms in 3DMark |
| Rotating indices so that triangles share vertices | 0–0.5 ms |
| Skipping the colour Clear | 1.7 ms in Adventure, but the driver cannot know whether the game will paint the whole screen |

## 6. Tools

- `python3 -I tools/tecra/nfs3/m2kgames.py NAME [-o option=value]`: only the game tests of 3DMark 2000, about 4 min; `-c` records frames with textures.
- `python3 -I tools/tecra/nfs3/carmarun.py NAME [-o option=value]`: Carmageddon 2 Demo from start to exit with frame timing, about 1 min.
- `python3 -I tools/tecra/nfs3/m2kframe.py DIRECTORY PREFIX -v 0,1,7`: a frame in variants for `FRAMEBENCH.EXE`, with the real textures (also from `nfsrun.py -t`).
- `ALPHA0.EXE` (`tools/tecra/bench/alpha0.c`): random blended frames with and without the `alphazero` option (with the letter `o`: `texopaque`, with textures replaced during the frame), comparing the image and the Z buffer; `t` measures time, `s` turns the stencil on.
- `BLTLAG.EXE` (`tools/tecra/bench/bltlag.c`): time from the start of a frame until it appears on the screen, in a program that presents with `Blt`; `j` random CPU work, `c` through a Clipper.
- `python3 -I tools/tecra/nfs3/framerun.py DIRECTORY NAME [obraz=0,3]`: runs them on the Tecra under the watchdog and compares the images with the first variant.
