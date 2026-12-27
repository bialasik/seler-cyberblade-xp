# Unreal Tournament: square around the crosshair, a frame at the screen edge and the slow intro

27 Dec 2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL `new` + original 6.50.6046 · [Polish version](../docs-pl/47-unreal-tournament.md)

**Status:** all three problems are fixed and checked on the Tecra: `[new] blendfix`, `[new] edgefix` and `[new] nopagelock`, on by default. The original driver has both image
errors and the page locking too. The fixes work in every game and do not recognise programs.

Game: Unreal Tournament, version 400, `D3DDrv.dll` (Direct3D 7), 16-bit colour.

## 1. Square around the crosshair (`blendfix`)

**Symptom.** In dark places a 64×64 rectangle is visible around the crosshair, one colour step darker than the background.

**Cause (certain, `BLENDTST.EXE`).** The crosshair is a texture with a black background, drawn with the factors ONE and INVSRCCOLOR: result = source +
destination × (1 − source). A black source should leave the destination unchanged. The chip, however, multiplies it by 255/256 instead of 1 and truncates, so the
darkest levels (1–3 in red and blue, 1–15 in green) lose one step. The rectangle of the texture becomes visible.

**Fix.** The pair INVDESTCOLOR and ONE gives the same formula (source × (1 − destination) + destination) and multiplies the destination by exactly 1:

| | ONE / INVSRCCOLOR | INVDESTCOLOR / ONE |
|---|---|---|
| A black source changes the destination | yes, the darkest levels | no |
| White source | correct | correct |
| Eight layers over the whole 640×480 screen | 13.3 ms | 13.6 ms |

`dp2_blend` (`hal/dp2.c`, `DP2_SCREEN`) swaps the pair in a copy of the commands, only for draws that use it. The game's own factors are restored before the
game changes or reads this state. Lights and explosions drawn with this pair have the same error in dark places.

Our OpenGL and Glide use the same factor code, so they have the same rounding error. It is not fixed there.

## 2. A 1-pixel frame at the top and on the left (`edgefix`)

**Symptom.** The first row and the first column of the image are not drawn and keep remains of old frames.

**Cause (certain: a frame recorded from the game and `EDGETST.EXE`).**

- The game clips walls to the screen itself and starts them at x = 0.000061–0.000092 and y = 0.000031–0.000061 instead of 0.
- The chip does not round coordinates to fractions of a pixel. An edge at 0 or before it covers pixel 0, an edge at 0.000001 does not. The same holds for every
  pixel of the screen and every edge.
- Cards of that era rounded coordinates to 1/16–1/256 of a pixel (likely, from the Direct3D documentation and memory, not measured), so there these values became 0.
- Nothing shows inside the image, because neighbouring triangles share vertices. The right and bottom edges are not affected, because there are no pixels behind them.

**Fix.** `dp2_edge` (`hal/dp2.c`) sets the x and y coordinates of triangles to 0 when they are above 0 by less than 1/512 of a pixel. It changes the vertices in place; when they
lie in ordinary memory of the game, the original receives a copy.

| `EDGETST`, full-screen rectangle starting at | Row 0 without the option | Row 0 with the option |
|---|---|---|
| −0.5 and 0 | 640 of 640 | 640 of 640 |
| 0.000001 and 0.00005 | 0 of 640 | 640 of 640 |
| 1/256 and more | 0 of 640 | 0 of 640 |

**Cost.** The `guard` option looks at every vertex anyway. One shared sieve for both options is cheaper than the former check of the range alone: 7.3 instead of 9.4 ns
per vertex (1000 vertices, measured on the Tecra). Only calls in which something stays in the sieve are examined exactly.

**Limitation.** The fix only knows the edge at 0. A view that starts in the middle of the screen (split screen, reduced view) may have the same gap.

## 3. Slow intro (`nopagelock`)

**Symptom.** Between seconds 2 and 10 of the intro after loading, the game runs at 4–10 frames per second and the longest frame takes 338 ms.

**Cause (certain: processor profile, the code of `DDRAW.DLL` and a measurement).**

- In this part the game uploads 40–100 textures per frame with `Blt`. The HAL itself spends about 20 ms on that; the rest of the time is lost outside it.
- Samples from `EIPPROF.EXE` (option `-r` of `eipmap.py`, raw samples with the stack) pointed at one place in `DDRAW.DLL` 4.08.01.0881. Before every `Blt` and `BltFast`
  from system memory DirectDraw asks its VxD to lock the pages of that memory, and to unlock them afterwards.
- It does so when the card does not report `DDCAPS2_NOPAGELOCKREQUIRED` (0x800 in `ddCaps.dwCaps2`). The original driver does not report it.
- The lock is needed by cards that read system memory themselves through physical addresses. Here the processor always copies: nothing in the whole original HAL
  reads the table of locked pages. The field next to it (`fpPhysicalVidMem`) is read only for AGP textures, where it means something else.

**Cost of the lock alone (`PAGELOCK.EXE`, desktop 1024×768×16, µs per `Blt` from system memory to the card):**

| Size | With the lock | Without | Difference |
|---|---|---|---|
| 16×16 | 131 | 6 | 125 |
| 32×32 | 139 | 14 | 124 |
| 64×64 | 181 | 48 | 133 |
| 128×128 | 332 | 203 | 129 |
| 256×256 | 1035 | 790 | 244 |

The copied content is correct in both cases. In Unreal Tournament one call costs about 2 ms, much more than in this test. I have not checked why.

**Intro, game in an 800×600×16 window, 40 s:**

| Time after loading | With the lock | Longest frame | Without | Longest frame | Textures per frame |
|---|---|---|---|---|---|
| 0–2 s | 19.3 fps | 78 ms | 41.0 fps | 35 ms | 27 |
| 2–4 s | 10.1 fps | 118 ms | 27.9 fps | 42 ms | 44 |
| 4–6 s | 6.9 fps | 172 ms | 24.6 fps | 47 ms | 63 |
| 6–8 s | 3.8 fps | 338 ms | 19.0 fps | 65 ms | 104 |
| 8–10 s | 4.2 fps | 303 ms | 21.2 fps | 52 ms | 83 |
| all (36 s) | 27.1 fps | 338 ms | 34.7 fps | 65 ms | |

This was measured with the bit set by `PAGELOCK.EXE h`. The finished option in the driver gives the same: over 30 s after loading 26.4 fps with `nopagelock=0` and 35.5 fps
with 1, and 4 against 19–21 fps between 6 and 10 s.

Half-Life: 15.3 → 14.9 ms per frame, longest frame 32 → 24 ms (one run each, the average is within the spread: 15.1 with the finished option). Carmageddon 2 uploads one texture per frame and gains nothing.

**Fix.** `no_page_lock` (`hal/newhal.c`) adds the bit in `CreateSurface`, because the `.drv` finishes the description of the card after `DriverInit` and DirectDraw fills it in
again after a mode change. An explicit `PageLock` by the game works as before.

**What remains.** The game still uploads up to 100 textures per frame in this part, because it divides the card's memory into fixed pools and the scene does not fit
in them. What is left is copying into the card's memory (15 ms per frame, a hardware limit, [33](33-d3d-plan.md)) and the work of the game itself.

## 4. Checked together (27 Dec 2026)

| Test | Result |
|---|---|
| Unreal Tournament, 800×600 window and 640×480 full screen | no square, no frame |
| Chip stalls in full screen (`D3DHANG.EXE`), all three options | 0 in 40 s of the intro and 40 s of a match |
| 20 `D3DBENCH` images in full screen and 20 in a window | identical to those before the changes |
| `BLTTEX` with image checking, with and without `texblt`, pages not locked | 0 errors |
| 3DMark 2000, six game tests (`blendfix` and `edgefix`) | differences up to 0.3% |
| 3DMark 2000, whole default set with all three, `z16=1` | 1689 points (v0.2.5: 1693) |
| `W2DTEST` (DirectDraw as in Tibia 7.6), 40 frames with image checking | 0 differences |
| Quake 3 `demo001`, 640×480, full screen | 62.7 fps (v0.2.5: 62.2–62.8) |
| GTA III in the city (`blendfix` and `edgefix`) | 45.7 ms per frame, no slowdown (51.6 before, street traffic is random) |
| Need for Speed III (`blendfix` and `edgefix`) | 25.5 ms per frame (25.7–26.5 before) |
| Half-Life | 15.1 ms per frame, as before |

Not checked with `nopagelock`: real DirectDraw games without Direct3D.
