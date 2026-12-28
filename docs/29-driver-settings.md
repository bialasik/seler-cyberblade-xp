# Driver settings: TRIDGL.INI and HAL.INI

19.12.2026. All OpenGL ICD (`tridgl.dll`) and our HAL (`trid9910.dll`) switches, with defaults and image effects. Sources: `gl/icd.c` (INI read), `hal/proxy.c`, `hal/newhal.c`, `hal/capture.c`; details and measurements in docs/07, docs/09, and docs/27.

**How to set them.** ICD reads `C:\TRIDTEST\TRIDGL.INI`, section `[gl]`, integer values (except `fullshot`), once when DLL is loaded into process: change takes effect next time program starts. Missing entry means table default. On Tecra file contains only `log=0` (`tools/tecra/q3/glini.sh` with no arguments restores this state). HAL reads `C:\TRIDTEST\HAL.INI` at `DriverInit`.

**“Changes image”** means an image different from parameter off, beyond differences between two unchanged runs (chip and game noise, docs/27 W3.1). All default changes are visually imperceptible; under plan rule (docs/27), user enabled them.

## 1. Changes image

| Parameter | Default | Default state | Image effect | Gain |
| --- | --- | --- | --- | --- |
| `zskip=4`/`5` | 0 | off | [Z16 bands](32-z16-bands.md) for large blended effects. Scissors may change rounding. 5 adds Z16 check in VRAM | 4 in Q3 1024×768 shortens time by 1.36%, scenes 937–942 by 7.3% |
| `guard` | 1 | **on** (since 19.12.2026) | Triangles crossing screen edge are drawn unclipped (chip guard band): different interpolation in these triangles, about 0.4% of frame pixels, 95% differ by 1–2 RGB565 levels | Quake 3: 640×480 +1.0 fps, 1024×768 +0.4 fps |
| `bgdefer` | 1 | **on** (since 19.12.2026) | Sky (Z=1) drawn after occluding world: sky color at occluder edges, dozens of pixels per frame by 1–2 levels (up to 9/255) | 1024×768 24.0 → 24.8 fps |
| `alphaclip` | 2 | **on** (mode 2, since 19.12.2026) | Large blended sprites drawn with scissors matching nonzero-alpha outline: 49–163 px in GLBENCH v, up to 15/255, like `glScissor` itself | 1024×768 23.8 → 24.0 fps, p95 63.1 → 60.7 ms |
| `dither` | 0 | **hardware dithering off** | No hardware dithering with `GL_DITHER` (enabled by default in OpenGL): visible bands instead of pattern at 16 bpp; `dither=1` enables chip dithering and disables `alphazero` then | about 0.7 fps (alphazero active) |
| `tex32` | 0 | **16-bit textures** | Textures without explicit size (`GL_RGB`, `GL_RGBA`) use RGB565/ARGB4444 instead of 8888: lower texture color depth, like TNT2-class 16 bpp drivers. Same with a 32 bpp desktop | less card memory and bandwidth; Quake 3 in 32 bpp with `tex32=1`: 640×480 45.7 → 44.3 fps |
| `lodfix` | 1 | **on** | Mipmap level choice shifted by +2/32…+3/32 so thresholds match OpenGL rule (chip underestimates lambda by 0–0.086). Image closer to OpenGL than without fix; GLBENCH unchanged | — (correctness) |
| `alphaclip=1` | 2 | off (old version) | Clip large sprites to octagon with new vertices: 139–487 px in GLBENCH, over 150/255 in game; with Z24S8 works like 2 ([docs/42](42-opengl-32bpp.md)) | replaced by mode 2 |
| `alphaclip=3` | 2 | off, experimental | Bands for 64×64 splashes, up to 9/255 channel change; Z16 only, with Z24S8 works like 2 | GLBENCH u 25.24 → 24.07 ms, [docs/36](36-blood-splatter.md) |
| `alphacut=N` | 0 | off | Skip fragments with alpha ≤ N/255 during blending (smoke, blood, particles); each pixel changes by at most N/255 | 1024×768 23.4 → 24.4 fps at N=32 |
| `texstrip` | 1 | **on** (level 1, since 23.12.2026) | Large triangles with a rotated texture drawn in vertical strips ([docs/41](41-texture-strips-plan.md)): up to about 1% of pixels by one RGB565 level. 1: one texture, Z unchanged; 2: two textures as well, isolated pixels with Z one step off | GLExcess scene 11 12 → 31 fps, overall +5%; Quake 3 1024×768 `r_picmip 0` with `2` 27.8 → 28.8 fps |
| `z16` | 0 | off | 32 bpp only ([docs/42](42-opengl-32bpp.md)): offer only formats with a 16-bit Z buffer. Z precision as in 16 bpp (close surfaces may flicker), no stencil | Quake 3 in 32 bpp: 640×480 45.7 → 55.0 fps, 1024×768 15.5 → 21.3 fps |
| `zslice=N` | 0 | off | 32 bpp with 24+8 Z only ([docs/42](42-opengl-32bpp.md)): Z buffer cleared every N-th frame (N = 2, 4, 8, 16), Z loses 1–4 of its 24 bits, stencil stays. GLBENCH scenes unchanged beyond chip noise | Quake 3 in 32 bpp with `zslice=8`: 640×480 45.7 → 47.9 fps, 1024×768 15.5 → 16.5 fps |
| `frontsort` | 0 | off | Sort opaque groups nearest-first: changes draw order, effect like `bgdefer` | none with `bgdefer=1`, slower at 640×480 (W3.2) |
| `sqclip=2` | 1 | off (mode 1 default) | Also clip black corners of large lights without mipmaps; not tested on Tecra | unknown |
| `tri=0`, `tex=0`, `hw=0`, `vram=0` | 1 | off (chip renders) | Mesa software rendering (swrast) partly or entirely: different filtering, LOD, and rounding, many times slower | — (reference, diagnostics) |
| `nokick=1` | 0 | off | Lists do not reach chip: black image | — (CPU cost measurement) |
| `null=1` | 0 | off | No rasterization, Clear, or display: blank image | — (CPU limit measurement) |

## 2. No image change: performance and correctness

| Parameter | Default | Default state | Function | Notes |
| --- | --- | --- | --- | --- |
| `hw` | 1 | on | Chip access through HAL block (`TridHalIcd`); requires HAL in `new` mode | 0: swrast only |
| `vram` | 1 | on | Window buffers as DirectDraw surfaces in card memory (G3) | |
| `tri` | 1 | on | Chip draws triangles, lines, and points from ICD lists (G4) | |
| `tex` | 1 | on | Textures in card memory, chip texturing | |
| `lclear` | 1 | on | Clear with 2D engine directly in ICD list instead of HAL Blt | |
| `lpresent` | 1 | on | Copy to screen (window) in ICD list instead of HAL Blt | |
| `earlyclear` | 1 | on | Full Clear sent immediately to idle chip | 44.0 → 44.7 fps (window) |
| `lazy` | 1 | on | List grows while chip is working | |
| `listkb=N` | 1 | 1 KB | How often to check whether to launch list | 4 = old behavior |
| `vreuse` | 1 | on | Triangle sharing edge with previous sends one new vertex | |
| `cmdreuse` | 0 | off | Skips repeated headers of subsequent triangles in one list. Independent of `vreuse`. [Validation](31-triangle-command-continuation.md) | 4 B per skipped header before alignment |
| `alphazero` | 1 | on (only without dithering) | Alpha > 0 test during blending where transparent fragment changes nothing | disables itself with `dither=1` (otherwise image would change) |
| `sqclip` | 1 | on | Dynamic lights clipped to square texture with black edge | 1024×768 22.7 → 23.4 fps |
| `lazyfinish` | 1 | **on** (since 20.12.2026, user decision) | `glFlush`, `glFinish`, and copy do not wait for chip; **deviation from** `glFinish` specification (profile E, docs/27): returns before chip work ends (ICD pixel readback, GDI in `.drv`, and HAL still wait for lists already handed to the chip; a program that reads the screen through GDI right after SwapBuffers may still see the previous frame, because the ICD thread launches the last copy a moment later). Waiting `glFinish` variant adds nothing in Quake 3 because game calls `glFinish` each frame (average 2.7 ms wait) | with `flip=1` (20.12.2026): 640×480 fullscreen 51.1 → 60.0 fps, 1024×768 24.8 → 29.2, 640×480 window 48.3 → 57.5 |
| `flip` | 1 | **on** (since 20.12.2026) | In fullscreen, change image origin instead of copying | alone: 640×480 51.1 → 51.0 fps, 1024×768 24.8 → 25.3; gain mainly with `lazyfinish=1` |
| `flipbufs` | 3 | **three buffers** (since 20.12.2026) | With `flip=1`, triple buffering: next frame draws to buffer removed from screen a frame earlier and does not wait for screen change acceptance. No vsync, so no extra control latency; 0.6 MB (640×480) to 1.5 MB (1024×768) extra card memory. If memory is short: two buffers | Quake 3 640×480 fullscreen 59.7 → 61.6 fps, 1024×768 unchanged (29.7); Serious Sam 48.7 → 49.6 |
| `texstage` | 1 | on | Change texture in use through staging buffer and 2D copy in list, without waiting for chip | Quake 2 with `sgis=1` 39.1 → 42.4 fps |
| `sync2d` | 1 | on | Protects texture copies and Clear in the list: off-screen triangles around them, and texture registers written again. Without it, a triangle after a change can have the wrong or the old texture, and with two texture units the chip sometimes stops ([docs/07](07-opengl.md), last section) | speed unchanged; Quake 2 with `sgis=1` without dark patches or hangs |
| `hangreset` | 1 | on | When the chip stops on a list of the ICD, the ICD resets it and the program goes on drawing. Every reset leaves a line in `C:\TRIDTEST\GLHANG.TXT` ([docs/07](07-opengl.md), last section) | speed unchanged; 505 successful resets on 505 hangs caused on purpose |
| `agptex` | 1 | on (since 20.12.2026) | In 32 bpp new textures go to AGP right away, and textures changed during the game move back to the card ([docs/42](42-opengl-32bpp.md)). In 16 bpp: when card memory fills, new texture goes to AGP memory (DirectDraw heap, AGP address in level registers, flag 2 in 0x2D0C/0x2D04) instead of evicting others; eviction only when AGP is full. `agptex=2`: diagnostic, AGP first. `agptex=3`: diagnostic, AGP first only for single-level textures (lightmaps; Quake 3 time unchanged, [38](38-second-texture-unit.md)). `agptex=4`: card first in 32 bpp too. GLBENCH image with textures in AGP identical ([docs/09](09-opengl-performance-16bpp.md)) | Quake 3 `r_picmip 0`: 640×480 44.3 → 46.6 fps, 1024×768 22.5 → 23.4, no evictions; `r_picmip 1` unchanged. Upload to AGP fast with `agpwc=1`. In 32 bpp 640×480 44.1 → 46.0 fps |
| `sgis` | 0 | off | `GL_SGIS_multitexture` in `GL_EXTENSIONS` | Quake 2 3.14 with it 42.4 fps, without 51.3 |
| `zskip=1`/`2` | 0 | off | Z bounds in RAM; 2 removes Z test for proven triangles | 1024×768 −0.33 ms, 640×480 +1.9 ms CPU |

Settings apply to all programs, with no per-game exceptions. `flip=1` with `lazyfinish=1` also works in Serious Sam (since 20.12.2026, docs/09).

## 3. Diagnostics (no image impact)

| Parameter | Default | Function |
| --- | --- | --- |
| `log` | 0 (1 until 25.12.2026) | Off so that everyday use does not write to the SSD; for debugging use `tecractl.py log on`, then `log off`. Measurement scripts turn it on themselves (`tools/tecra/logon.sh`). Log `C:\TRIDTEST\TRIDGL.LOG`: `Drv*` calls, counters, `prof:` profile at context end |
| `frametimes` | 0 | Times between SwapBuffers in log (requires `log=1`) |
| `coverage=1`/`2`/`3`/`4` | 0 | Profile area, UV corners, Z16 samples, triangles for `texstrip` (requires `log=1`, enables `frametimes`) |
| `cpuprof` | 0 | CPU profile of array path, W4.0 (requires `log=1`, about 0.5 ms/frame overhead) |
| `grid` | 0 | 32×32 back-buffer samples at each SwapBuffers to `GRID.BIN` (waits for chip); samples in 16 bpp only |
| `fullshot=N,N,…` | empty | With `grid=1`: full dumps of specified frames to `Fnnnnn.RAW`, in 16 and 32 bpp (buffer pixels, 2 or 4 bytes) |
| `delayus=N` | 0 | Wait N µs at SwapBuffers (align run speeds) |
| `guardlim=N` | 2048 | Guard band `guard` limit in pixels |
| `zmargin=N` | 8 | Z margin (Z16 units) for `zskip` and `bgdefer` |
| `zalways` | 0 | ALWAYS Z test without write instead of disabled test (G5 trial) |

## 4. HAL.INI (`trid9910.dll`)

| Section and parameter | Default | Function | Image |
| --- | --- | --- | --- |
| `[hal] mode` | `orig` | `orig`: original only; `measure`: counters and events; `new`: our callbacks (docs/06). ICD renders on chip only in `new` | unchanged |
| `[hal] log` | 0 (always logged until 25.12.2026) | 1 adds a line to `C:\TRIDHAL.LOG` on each `DriverInit` (every program using DirectDraw). With 0 only the first HAL start error is written. Read once, at Windows start | unchanged |
| `[hal] capture=KB` | 0 | Save original command lists to shared memory (CAPDUMP) | unchanged |
| `[new] blt`, `lock`, `flip`, `status`, `queue` | 1 | N1 replacement groups (Blt, Lock, Flip, status, write queue 0x2F00) | unchanged |
| `[new] novsync` | 0 (1 on Tecra) | Each Flip without waiting for refresh (adds `DDFLIP_NOVSYNC`, including original Flip for D3D); requires `flip=1` | possible screen tearing |
| `[new] forcevsync` | 0 | Diagnostic: removes `DDFLIP_NOVSYNC` from every Flip (`novsync` takes precedence). For D3D original does not wait for refresh anyway, so Flip rate does not change (GTA3, 19.12.2026) | like vsync where our code does Flip |
| `[new] bus128` | 0 | Diagnostic (docs/33): after each `DriverInit` and at `Flip`, sets 128-bit flag in G+0x5E, 0x2126 bit 1, and resets AGP unit (CR3A bit 2). Read at each `DriverInit`, works without Windows restart. No D3DBENCH gain (20.12.2026) | unchanged |
| `[new] agpwc` | 0 | Experiment (docs/33, D7): on each `DriverInit`, HAL loads `TRIDMSR.VXD` from `C:\WINDOWS\SYSTEM` and changes MTRR1 type (F0000000–F1FFFFFF, DirectDraw AGP texture heap) from UC to WC only with exact register layout as on Tecra. Disable with `agpwc=0` and restart Windows (BIOS sets UC). AGP texture upload 65 → 543 MB/s, D3DBENCH `upload` 24.1 → 10.0 ms; no FPS change in fixed scene. State in `C:\TRIDHAL.LOG` (`agpwc N`). Tested on Tecra 20.12.2026 (`agpwc 1`, `upload` 24.1 → 9.7 ms). Not checked: longer use and whether anything uses F0000000–F0BFFFFF | unchanged in trial |
| `[new] z16` | 0 | The D3D device description reports only a 16-bit Z buffer ([44](44-nfs3-d3d-plan.md)). Affects DirectX 5 and older games, which take the depth from this description; newer ones use a separate format list and do not change. Read at each `DriverInit`, takes effect at the next game start. Need for Speed III at 1024×768×16: frame 36.3 → 29.8 ms (25.12.2026) | less Z precision: distant surfaces may flicker |
| `[new] maxq=N` | 2 (0 in v0.2.2) | At most N D3D frames in the chip after a Flip, including the one being drawn; the CPU waits for the rest ([44](44-nfs3-d3d-plan.md)). Up to v0.2.4 the limit counted lists, so `maxq=1` slowed down very long frames (GTA III in the city, [46](46-direct3d-plan.md) section 3h). 0: as the original (4 lists, 3 waiting). Display latency: about 5 frames in the original, 3 with 2, 2 with 1. The value 1 takes 2–5% fps in the CPU-limited tests of 3DMark 2000. Applies to full screen: Flip and, with `kick=1`, games that present with `Blt` without a Clipper, such as Half-Life ([46](46-direct3d-plan.md) section 3e). Read at the first D3D context, takes effect at the next game start | unchanged |
| `[new] opaque` | 1 (0 in v0.2.2) | Direct3D without blending where it changes nothing: untextured triangles with alpha 255 and `SRCALPHA`/`INVSRCALPHA` blending ([44](44-nfs3-d3d-plan.md), step 3a). The original receives a corrected copy of the `DrawPrimitives2` commands. In a game where this does not pay off, or which is limited by the CPU and not the chip, checking goes to sleep and tries again every 128 frames (section 4d there, [46](46-direct3d-plan.md) section 3c). Read at the first D3D context, takes effect at the next game start. Need for Speed III 1024×768: 16 bpp 29.6 → 27.9 ms, 32 bpp 52.7 → 48.8 ms per frame (25 Dec 2026) | unchanged |
| `[new] alphazero` | 1 (0 up to v0.2.3) | Direct3D skips fully transparent texture pixels when blending `SRCALPHA` with `INVSRCALPHA` or `ONE`, if the game does not use the alpha test itself and does not write Z ([46](46-direct3d-plan.md) section 3c). Sleeps in the same games as `opaque`; `gate=0` turns off sleeping for both, for tests only. Read at the first D3D context, takes effect at the next game start. 3DMark 2000 Helicopter: frames about 3% shorter, no difference in the other games measured (26 Dec 2026) | unchanged beyond chip noise |
| `[new] texopaque` | 0 | Direct3D without `SRCALPHA`/`INVSRCALPHA` blending for textures in which every texel is opaque; the HAL checks this when the texture is uploaded ([46](46-direct3d-plan.md) section 3d). Needs `texup`, `blt=1` and `lock=1`, sleeps in the same games as `opaque`. Takes effect at the next game start. Need for Speed III 1024×768: 16 bpp 28.1 → 25.7 ms, 32 bpp 47.4 → 42.6 ms per frame, no difference in the other games measured (26 Dec 2026) | one colour step of difference on such textures |
| `[new] guard` | 1 | Clips to the chip range (−2048…+2047) the triangles and lines that a game passes directly in screen coordinates; without it the chip stalls on them for about 5 s (GTA III, [45](45-gta3-stalls.md)). Read at the first D3D context, takes effect at the next game start | unchanged; 0 restores the original behaviour |
| `[new] blendfix` | 1 (after v0.2.5) | `ONE`/`INVSRCCOLOR` blending done as the equivalent `INVDESTCOLOR`/`ONE`, which the chip computes exactly ([47](47-unreal-tournament.md) section 1). Read at the first D3D context, takes effect at the next game start | the black background of crosshairs, lights and explosions no longer darkens the image by one step; 0 restores the original behaviour |
| `[new] edgefix` | 1 (after v0.2.5) | No 1-pixel gap at the left and top screen edge: triangle coordinates above 0 by less than 1/512 of a pixel become zero, because the chip does not round them itself ([47](47-unreal-tournament.md) section 2). Read at the first D3D context, takes effect at the next game start | Unreal Tournament without the frame; 0 restores the original behaviour |
| `[new] dropempty` | 1 (after v0.2.6) | Direct3D without the triangles of indexed lists that cover no pixel, because they lie off the screen or between pixel centres ([48](48-helicopter-plan.md) section 3a). Sleeps when the CPU does not wait for the chip or when few triangles are empty. Read at the first D3D context, takes effect at the next game start | 3DMark 2000 Helicopter High 99.2 → 95.3 ms per frame; image unchanged; no gain in games limited by the CPU |
| `[new] nopagelock` | 1 (after v0.2.5) | DirectDraw does not lock the pages of system memory before every `Blt` from it; the HAL reports `DDCAPS2_NOPAGELOCKREQUIRED`, because the processor always does the copying anyway ([47](47-unreal-tournament.md) section 3). Also applies to DirectDraw games without Direct3D. Read at every `DriverInit`, takes effect at the next game start. Unreal Tournament, the slowest 2 s of the intro: 3.8 → 19.0 fps (27 Dec 2026) | no change |
| `[new] texup` | 2 (0 up to v0.2.3) | Texture streaming during the game (`TEXBLT`, DirectX 7 and 8) without stopping the chip ([45](45-gta3-stalls.md) section 4). 1: copies once the chip has finished what it is drawing. 2: also while it draws. 0: as the original. Read at the first D3D context, takes effect at the next game start. GTA III: 19 → 0 hitches in 8 s of the intro, 3DMark 2000 score unchanged (25 Dec 2026) | unchanged |
| `[new] texblt` | 1 (0 up to v0.2.3) | The same for textures uploaded with `Blt` from system memory (DirectX 5–7 games, [46](46-direct3d-plan.md) section 3b). A texture in use gets a new place in video memory, so nobody waits. Needs `texup`. Read at the first D3D context, takes effect at the next game start. Half-Life: Uplink 17.6 → 15.1 ms, with the flashlight 22.6 → 17.0 ms per frame (26 Dec 2026) | unchanged |
| `[new] kick` | 1 (0 up to v0.2.3) | The chip starts drawing during the frame when the game waits for it anyway ([46](46-direct3d-plan.md) section 3a). In other games the option sleeps by itself. `kickb` (256) is the smallest list in bytes, `kickus` (500) the shortest interval between starts in µs. Read at the first D3D context, takes effect at the next game start. Carmageddon 2: 35.0 → 25.7 ms per frame (26 Dec 2026) | unchanged |
| `[new] e1` | 0 | Windowed D3D without pipeline flush (E1 experiment) | unchanged in tests; DOS switching untested |
| `[new] win2d` | 1 | With exactly one windowed D3D context in the calling process, Blt (also clipped) and GetBltStatus go through our MMIO code and the write queue instead of the original, which would put them in its command lists ([11](11-tibia.md)); needs `queue=1`. Read at the first D3D context. Main part of the Tibia 7.6 in-game gain 15.8 → 26.4 FPS (22.12.2026) | W2DTEST checks 2D → 3D order, 0 differences |
| `[new] qmax` | 6000 | Write queue limit in thousands of cost units (row 30, operation 600, 1×1 repeat with D3D 450; 6000 is about 14 ms of chip work), range 500–12000. Read at `DriverInit` and at the first D3D context. Above 6000 the gain in Tibia 7.6 is within noise and the worst Lock and GDI wait grows ([11](11-tibia.md)) | unchanged |
| `[new] qold` | 0 | Old queue cost model, for comparisons; limit capped at 6000 | unchanged |
| `[new] scale3d` | 0 | Unkeyed stretch Blt drawn as one textured triangle on the 3D engine instead of 2D copies ([11](11-tibia.md)); needs `blt=1`. Read at `DriverInit` and at the first D3D context, takes effect at the next game start. Tibia 7.6 in game 30.8 → 47.9 FPS (22.12.2026) | W2DTEST, DDTEST (19 sizes) and Tibia match HEL pixel for pixel |

## 5. Default configuration summary

Enabled and image-changing: `guard=1`, `bgdefer=1`, `alphaclip=2`, `texstrip=1`, `lodfix=1` (toward OpenGL), and `dither=0` and `tex32=0` (16 bpp quality choices). Since 20.12.2026 fast profile: `lazyfinish=1` (`glFinish` without waiting for chip) and `flip=1`; earlier profile matched `glFinish` (`lazyfinish=0`, no `flip`). Textures go to AGP after card memory fills (`agptex=1`), and right away in 32 bpp. In 32 bpp Z has 24 bits plus stencil; `z16=1` and `zslice=8` trade part of that precision for speed.

## 6. “3D Driver” and “Glide” tabs in Display Properties

`TRIDCFG.DLL` (`cfg/`, run `make` there) adds “3D Driver” and “Glide” tabs in Display Properties: Display → Settings → Advanced, beside Trident's “Refresh Rate Control” tab. Registration like Trident's (`TDisPlus.dll`): CLSID with `InProcServer32` and entry `Display\0001\shellex\PropertySheetHandlers\3D Driver` (`cfg/tridcfg.reg`, unregister `cfg/untridcfg.reg`). English labels (user decision, 19.12.2026).

- Checkboxes: 17 OpenGL options from `TRIDGL.INI` [gl] (`guard`, `bgdefer`, `alphaclip=2`, `lodfix`, `dither`, `tex32`, `sqclip`, `alphazero`, `earlyclear`, `texstage`, `sync2d`, `agptex`, `lazyfinish`, `flip`, `flipbufs`, `sgis`, `log`) and 18 from `HAL.INI` (`[hal] mode=new`, `[new] novsync`, `blt`, `lock`, `flip`, `status`, `queue`, `e1`, `agpwc`, `scale3d`, since 25 Dec 2026 `texup`, `maxq`, `opaque` and `z16`, and since 26 Dec 2026, after release v0.2.5, `texblt`, `kick`, `alphazero` and `texopaque`). “Description” field shows description for selected option.
- “Smooth texture loading” writes `texup=2`, “Lower input lag” writes `maxq=2`. `texup=1` or `maxq=1` entered by hand also show as checked and stay until that box is changed.
- “PCI retry off” field (20.12.2026) in DirectDraw/Direct3D group: string value `PCIRetryOff` = “1” in `tConfig` subkey of driver key (`Display\NNNN`, where `DEFAULT\drv` = `trid9910.drv`; on Tecra `0001`); empty field deletes entry. Original `.drv` reads it at Windows startup and disables PCI retry on card (CR55 bits 6–7, CR62 bit 6). CPU write to card memory 116 → about 195 MB/s, no game change (docs/33). Off by default, as in Trident driver; on Tecra enabled since 20.12.2026.
- “Apply” writes only values that differ from defaults to INI (default is removed). OpenGL changes apply next program start; `scale3d`, `texup`, `texblt`, `kick`, `maxq`, `opaque`, `alphazero`, `texopaque` and `z16` next game start; other HAL options after Windows restart (the tab mentions the restart only when such an option changed).
- “Defaults” sets defaults from this document, with new HAL enabled (`mode=new`), thus also disables `novsync`.
- Tecra install: `TRIDCFG.DLL` to `C:\WINDOWS\SYSTEM`, `regedit /s TRIDCFG.REG`. Display Properties window holds library open, so close it before replacing.
- Tested on Tecra 19.12.2026: tab visible, labels fit in fields. 25 Dec 2026, after adding the four Direct3D boxes (the description moved to the bottom of the page): boxes and descriptions fit, “Apply” writes and removes the new options, “Defaults” restores the defaults (`cfg/tests/uidrive.c`). 26 Dec 2026: the same with the boxes for `texblt`, `kick`, `alphazero` and `texopaque`; the rows are closer together and the “Defaults” button is below the OpenGL column.
- A new version can be tested without installing it: `CFGHOST.EXE CFGNEW.DLL` (`cfg/tests/cfghost.c`) opens a window with the pages from the given file. “Apply” then writes to the real INI files.

**“Glide” tab** (`cfg/glidepg.c`, 23.12.2026) writes `C:\TRIDTEST\GLIDE.INI`, which the libraries `GLIDE2X.DLL`, `GLIDE3X.DLL` and `GLIDE.DLL` read when a game starts. The visibility rules are in [43](43-glide-plan.md), section 3.

- “Show a Voodoo 3 to”: `[glide] rules` 1 (games without OpenGL and Direct3D, default), 0 (all), 2 (none).
- The “Games” list shows programs that have looked for Glide (`[auto]`) and the user's choices (`[games]`), with the result and the reason. “Selected game”: Automatic, Show Glide, Hide Glide. “Add…” adds a game before its first start; “Remove” deletes both entries, so the game's files are checked again.
- Options: `vsync`, `bufs`, `dither`, `log` and the start gamma. “Defaults” leaves the game list alone.
- Start gamma: without an entry in `GLIDE.INI`, the environment variables of the 3dfx driver count (`SST_GAMMA`, `SST_RGAMMA`, `SST_GGAMMA`, `SST_BGAMMA`), and without those it is 1.3.
- The text beside “Defaults” says whether the libraries are installed (the `KnownDLLs` entries and the files they point to). If another program has replaced one of them in `SYSTEM`, a “Repair library” button is there instead: it puts ours back and keeps the other one in `SYSTEM\SELER` with the extension `.OLD`.
- `cfg/tests/uidrive.c` operates the windows in tests: it opens Display Properties, presses buttons and takes screenshots. Tested this way on the Tecra: every switch, adding and removing a game, “Defaults”, “Repair library” and the saved file.
