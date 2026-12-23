# Plan: native Glide (games for Voodoo 1, 2 and 3)

23 Dec 2026 · stages V0–V4 done · [Polish version](../docs-pl/43-plan-glide.md)

**Goal.** Games that need a 3dfx card see our chip as a Voodoo 3 and draw with it directly. Games that also have OpenGL or Direct3D use those first.

**Status.** `glide2x.dll` draws on the Tecra without any OpenGL layer. It passes the conformance tests and runs four games and three official 3dfx demos (section 7). Two of the games support only Glide. The rule that hides Glide from games with another engine also works. The library is not in the installer yet.

**User decisions (23 Dec 2026):**

- in games with OpenGL or Direct3D, Glide disappears completely, menus included; a per-game switch brings it back,
- the `glide/` directory may use LGPL 2.1 (not needed after all: everything is MIT),
- DOS games with a separate `glide2x.ovl` are in scope, as the last stage.

## 1. One identity for Voodoo 1, 2 and 3

Separate "Voodoo 1", "2" and "3" modes are not needed. The real Voodoo 3 driver reports itself in Glide 2.x as a plain Voodoo ([3dfx Glide sources](https://github.com/sezero/glide), `glide2x/h3/glide/src/gpci.c`), and we report the same:

| Field | Value in the Voodoo 3 driver |
| --- | --- |
| card type | `GR_SSTTYPE_VOODOO` (0), the same as Voodoo 1 |
| frame buffer memory | 16 MB |
| texture units (TMU) | 2, each reporting 2 MB |
| name in Glide 3.x | "Voodoo3 (tm)", vendor "3Dfx Interactive" |

| File | For | Stage |
| --- | --- | --- |
| `glide2x.dll` | most games from 1997–1999 | works, 131 functions |
| `glide3x.dll` | later games | V6 |
| `glide.dll` | the oldest games; a separate interface, not a subset of 2.x | V6 |
| `glide2x.ovl` | DOS games | V7 |

## 2. What our chip can do

| Glide feature | On our chip |
| --- | --- |
| 565 color, 16-bit Z | the same |
| Blending, alpha test, masks, clip window | the same functions ([docs/08](08-3d-registers.md)) |
| Palettized textures | palette in the chip, one per unit, filtered after the lookup as on Voodoo; a change in the list costs about 6.8 µs |
| Chroma key | chip registers; for palettes, alpha 0 in the entry |
| W buffer (4-bit exponent, 12-bit mantissa) | the same format, inverted: `Voodoo = 0x10000 − ours` when 1/w is multiplied by 2, so the depth test is reversed |
| Fog table, 64 entries by w | computed at vertices, with triangles cut where the table changes slope (section 7) |
| Combiners: TMU1, TMU0, color | two stages instead of three (section 7) |
| Direct frame buffer access (LFB) | DirectDraw surfaces; CPU reads are slow (about 0.8 µs per pixel) |
| 512×384, 320×240 and 640×400 modes | set directly by the `.drv`; sizes it does not know are drawn off-screen and stretched with one triangle |
| Gamma | DAC ramp, 1.3 at start as in the Voodoo 3 driver |

**Texture memory is 1:1.** In Glide the game lays out textures in TMU memory itself. We reserve 2 × 2 MB in video memory and treat it as that memory, so a download is a write to the given address. 16-bit formats are read directly, and 8-bit formats become P8 with a suitable palette. Only ARGB8332, AYIQ8422, AP88 and the smallest mipmaps are expanded elsewhere.

**Fill rate.** Measured with `GLBENCH`, with Z test and write and three layers per screen: 90 fps at 640×480 with one texture and 73 fps with two, 35 and 28 fps at 1024×768. That is about 83 and 67 Mpix/s. On paper Voodoo 1 has 50, Voodoo 2 has 90 and Voodoo 3 2000 has 143 Mpix/s. Games for Voodoo 1 and 2 should run well at 640×480; high-resolution Voodoo 3 performance is out of reach.

## 3. OpenGL and Direct3D first

Games usually detect Glide by loading `glide2x.dll`, so the library decides for whom it is visible:

| Order | Condition | Decision |
| --- | --- | --- |
| 1 | entry for the game in `GLIDE.INI` | as the entry says |
| 2 | DOS program | visible |
| 3 | the program imports Glide statically | visible (it cannot start without it) |
| 4 | the program name contains `3dfx`, `glide` or `voodoo` | visible (a separate program for these cards, such as `Carma2_3Dfx.exe`) |
| 5 | the game loads Glide at run time and its files contain Direct3D or OpenGL | hidden |
| 6 | the game loads Glide at run time and has nothing else | visible |

- **Hidden** means that `LoadLibrary` fails, as on a computer without a 3dfx card. `DllMain` refuses, and Windows 98 shows no message box.
- **Detection** scans the EXE and DLL files in the game's directory and its subdirectories once, for Direct3D interface identifiers and the name `opengl32`. It skips 3dfx drivers and DirectX files that lie next to the game. The result goes to the INI file.
- **Gap:** a game that imports Glide statically and also has Direct3D picks its own default.
- **Old libraries in game directories.** Many games ship their own `glide2x.dll`. The `KnownDLLs` key makes Windows 98 start with the system directory. It works on the Tecra without a restart, but not for loads with a full path or without `.DLL`.

A test program started from game directories on the Tecra (`glide/tests/rules.sh`) got the expected result in all 12 cases:

| Case | Result | First scan |
| --- | --- | ---: |
| Opposing Force Demo | hidden | 3.7 MB, 91–157 ms |
| Half-Life: Uplink | hidden | 0.8 MB, 18–50 ms |
| Quake 2 Demo, Quake 3 Demo | hidden | under 50 ms |
| Carmageddon 2 Demo | hidden | 3.6 MB, 176 ms |
| program with `3dfx` in its name in the Carmageddon 2 directory | visible | no scan |
| directory without Direct3D and OpenGL | visible | 3 ms |
| static import from the Opposing Force directory | visible | no scan |
| `[games]` entry with a program name or a full path | as the entry says | no scan |

```ini
[glide]
rules=1          ; 0: Glide visible to every program
[games]
diablo.exe=1     ; 1 visible, 0 hidden; a full path wins over a name
[auto]           ; scan results; delete a line to scan again
```

## 4. Out of scope

- **DOS games with Glide built into the program.** They access Voodoo 1 registers directly and, according to [VOGONS](https://www.vogons.org/viewtopic.php?p=824853), do not work on a real Voodoo 3 either.
- **Destination alpha buffer** with 565 color: the chip has nowhere to store it.
- **The 22-bit output filter** of Voodoo 3, and SLI.

## 5. Sources and structure

```text
game ── glide2x.dll ── glide/ (API, state, textures, combiners) ── gl/hw.c ── command lists ── CyberBlade XP
game ── opengl32 ── tridgl.dll (Mesa) ─────────────────────────────┘
```

- **[RetroGPU](https://github.com/ranulphus/RetroGPU) (MIT)** provides the Glide 2.x interface description, part of the API code, 27 conformance tests and 50 reference images from real Glide on an emulated Voodoo. It is native Glide 2.x for DOS on Matrox cards. `scripts/fetch-retrogpu.sh` downloads the test sources.
- **Our own code:** drawing, texture memory, the second texture unit, combiners, fog, display modes and the Windows part.
- **The chip layer** is `gl/hw.c` and `gl/crt9x.c` from our OpenGL driver, compiled without changes. The HAL is unchanged too.
- **Read only, not copied:** [velocity9x](https://github.com/michaeldale/velocity9x), [glide-ng](https://github.com/eugenenuke/glide-ng) and [Glidulator](https://github.com/ElTentakel/Glidulator) (GPL), and the [3dfx sources](https://github.com/sezero/glide).
- **Trademark.** The 3dfx license forbids using the GLIDE name without permission. File names and strings returned to games are needed for compatibility, but the product is not named that way and does not use the logo.

## 6. Stages

| Stage | Scope | Criterion |
| --- | --- | --- |
| **V0** Hardware questions (done) | palette, W mode, fog table, `KnownDLLs`, refusal in `DllMain` | an answer to every question |
| **V1** Common layer (done) | `gl/hw.c` used unchanged | OpenGL driver unchanged |
| **V2** Glide 2.x base (done) | start, window, Clear, Swap, triangles, lines, Z, blending, LFB | reference images match |
| **V3** Textures and combiners (done) | 1:1 memory, palettes, mipmaps, two units | reference images match, own test t30 |
| **V4** First games (done) | W buffer, fog, chroma key, gamma, scaled resolutions | three games from menu to gameplay |
| **V5** Engine choice (rule done; settings tab and installer not) | rules from section 3 | Half-Life and Quake 2 stay on OpenGL, a Glide-only game works without settings |
| **V6** Glide 3.x and `glide.dll` | vertex arrays, contexts, Voodoo 3 extensions | 3.x tests and one game |
| **V7** DOS | `glide2x.ovl` | one DOS game and a clean return to Windows |

Until V5 is finished, the library lies only in the directory of the tested game.

## 7. Results after V4 (23 Dec 2026)

`make -C glide` builds `build/glide2x.dll`. Until V5 is finished, it lies only in the directories of the tested games, so other programs do not see it.

### Games and demos

All at 640×480 with default settings, waiting for the 60 Hz screen refresh if the program asks for it. The fps are averages of the game or scene itself, without loading.

| Program | Where Glide comes from | fps | Frame compared with the Voodoo model |
| --- | --- | ---: | --- |
| Need for Speed II SE Demo | 3dfx only | 40.4 | 0.04% of pixels differ |
| Carmageddon 2 Demo | separate program `Carma2_3Dfx.exe` | 32.1 | 2.45%, only text and the map, which the game writes straight into the buffer |
| Uprising Demo | 3dfx only | 55–60 | matches except for the cockpit, which the game writes straight into the buffer |
| Opposing Force Demo | the game's `3dfxgl.dll` | 53.8 | 0.02% |
| Donut (3dfx demo) | bump mapping with two TMUs | 52 | 0.21% |
| Valley of Ra (3dfx demo) | two textures, shadows | 36 | 2.4%, almost only the 3dfx logo, which the library draws |
| Wizard's Tower (3dfx demo) | transparency, fog | 33 | 2.4%, the logo as above |

- **From menu to gameplay:** Uprising (Single Player → Play Demo → Training 1; Quickstart does nothing in the demo) and Carmageddon 2. Need for Speed II SE starts directly in the race, and Opposing Force plays a recording.
- **The 3dfx demos** come from the archive at <https://3dfx.retropc.se/artwork.html>. They were made for a gamma of 1.7 as on Voodoo 1. We start at 1.3 like Voodoo 3, so they look dark; `gamma=170` makes them brighter.
- **F-16 Multirole Fighter Demo** is downloaded but not unpacked (old InstallShield format).
- **The seams in the sky** of Valley of Ra are in the demo's texture; the model shows them too.

### Conformance tests

`glide/tests/run.sh [-p] NAME tNN...` runs the RetroGPU tests and our own in one process on the Tecra and compares the images. Test t23 is a DOS timing benchmark and does not work in Windows.

| Scope | Result on the Tecra |
| --- | --- |
| 50 images from an emulated Voodoo 1 (t01–t22, t24–t27) | 49 match; `t22_d` differs on purpose (see below) |
| two texture units (t30, reference computed from the manual's formulas) | 16 combiners in 3 views, all match |
| trilinear filter with levels split between two TMUs (t31) | smooth transitions, judged by eye |
| 512×384, 320×240 and 640×400 stretched to 640×480 (t32) | whole image, borders intact |
| clearing the background under a cockpit (t33): W buffer, Z buffer and `oow` = 65536 | matches the ordinary drawing order (at most 2 pixels differ) |
| garbage in unused vertex fields (t34) | same image as with zeros |
| two textures and color, that is, a third stage (t35) | matches the formulas |
| alpha test on a filtered texture (t36) | 22 conditions × 10 formats and filters, all match |
| two game buffers with three in the card (t37) | after 90 random frames both buffers equal the model bit for bit |
| texture replaced right before use (t38) | 415 replacements of up to 128 KB, no error |
| game crash and exit without closing the window (x01, x02) | the next tests run without a restart |

**Deliberate differences from Voodoo 1:** start gamma 1.3 as in the Voodoo 3 driver instead of 1.7 (`t22_d`); fog from the Z coordinate works as in the Voodoo 3 driver (Voodoo 1 does not compute it); in `t04`, 0.08% of the pixels differ, all within 1/16 pixel of a triangle edge.

**A frame from a real game.** The option `trace=N` writes frame N (state, triangles, textures) to `C:\TRIDTEST\GLTRACE.BIN`. `glide/tests/voodoo.py` draws it on the Mac with the Voodoo formulas and compares it with our image, which shows whether the image is wrong or the game simply looks that way. Use `trace=N shot=N+1` to get a matching pair. The model does not know pixels written straight into the buffer.

### Lessons (all certain)

- **Table fog** is piecewise linear in 1/w, and 1/w is linear on the screen. A triangle cut at the segment borders therefore has the same fog as on a Voodoo. The borders are common to all triangles, so neighbors do not separate.
- **Texture repeats.** At 2048 repeats (512 still works) the chip loses coordinates. From 16 repeats up we subtract whole multiples.
- **A product of two interpolated values,** such as color times alpha, must be computed by the chip; at vertices it comes out linear.
- **The `*_COMPARE_TO_BIAS` modes** compare a constant with the buffer but write the pixel's real depth. Games use them to clear the background under a cockpit drawn earlier. The chip has one value for both purposes, so we draw twice: color with the constant depth and no depth write, then depth alone. In the second step the depth buffer is also bound as a 565 texture, and the color key protects the cockpit pixels.
- **The Voodoo 1/w counter** has a 16-bit integer part. An `oow` of 65536 wraps to zero, the farthest depth, and Uprising clears its background this way. Without the wrap the background hid the whole world.
- **The chip's filter lowers alpha** by 1–2 of 255 ([08](08-3d-registers.md)). An "alpha equals 255" test therefore rejected almost all of the trees in Uprising. The threshold is now shifted by this loss.

### Three Voodoo stages on two chip stages

The sum, difference or blend of two textures times vertex color needs three operations, and the chip has two. Where blending allows it, a second pass over the same triangles multiplies in the color (`g2_cb_post` in `glide/cb.c`). The bump mapping in the Donut demo works this way. The remaining cases are approximated and logged; none occurred in the tested games. `grTexDetailControl` (used by Carmageddon 2) and edge antialiasing are ignored.

### Speed

**Third buffer.** With two buffers, a frame that takes longer than one screen refresh waits for the next one, so 24 ms becomes 33 ms. A game that asks for two buffers now gets three if card memory allows (`bufs=2` turns this off). It still sees two: after a swap, the back buffer holds its previous frame, copied by the chip, unless the game clears the whole screen first.

| Game | two buffers | three buffers |
| --- | ---: | ---: |
| Need for Speed II SE | 28.6 | 40.4 |
| Opposing Force, `blast2`, frames 100–500 | 39.4 | 53.8 |
| Valley of Ra | 30 | 36 |
| Carmageddon 2 | 28.1 | 32.1 |

The 3D engine makes the copy. After a 2D copy of the whole screen, triangles in the same list did not wait for it to finish, and in Uprising the old frame covered part of the new one. Texture copies of up to 128 KB do not have this problem (t38).

**List step.** Starting a list costs the CPU about 10 µs. Carmageddon 2 started about 380 per frame and ran at 21.6 fps. The step now grows from 1 to 16 KB while the chip is idle and returns to 1 KB when it is busy: about 30 lists per frame and 28.1 fps with two buffers.

**Space for state changes.** It was larger than the list step, so lists started on a busy chip and the CPU waited for it, about 44 times per frame in Opposing Force. The fix gave 40.1 fps instead of 30.0.

### The chip hang in Uprising and its cause

Once the world was visible, the chip stopped within the first frames of the mission and took the whole system with it. The recorded list (`glide/hang.c`, `glide/tests/hangdec.py`) could be replayed in a loop (`glide/tests/replay.sh`) with parts switched off:

| List replayed while the CPU writes to card memory | Hangs |
| --- | ---: |
| unchanged: 19 2D texture copies squeezed between triangles | 20 in 83 |
| the same without CPU writes | 2 in 200 |
| without the 2D copies | 0 in 200 |
| without the two dummy 1×1 copies after each copy | 0 in 3000, but the image is wrong |
| list ends before every copy | **0 in 1000**, image matches the reference |

Conclusions (behavior certain, mechanism probable): the 3D engine does not wait for the 2D engine. The two dummy copies are only a delay: without them a triangle reads the texture before the copy is done, and with them the chip can stop. Every 2D operation that follows triangles therefore starts a new list (`g2_cb_2d`), and a new list starts only on an idle chip. Since this fix, none of the games in the table has hung the chip.

**Reset after a hang.** If a list does not finish within a second, the library writes it to `C:\TRIDTEST\GLHANG.BIN` and resets the engine (sequence in [03](03-win98-driver-analysis.md)). Verified: after the reset the game drew 625 more correct frames and Windows kept running without a restart.

**The OpenGL driver has the same pattern** (`stage_level` in `gl/hwtex.c`: a texture copy in the list after triangles). I have not seen a hang from it; it should be checked and, if needed, fixed separately.

### Options

`C:\TRIDTEST\GLIDE.INI`, section `[glide]`:

| Option | Default | Meaning |
| --- | ---: | --- |
| `log` | 0 | log to `C:\TRIDTEST\GLIDE.LOG` |
| `dither` | 0 | dithering as the game asks |
| `vsync` | 1 | waiting for the refresh as the game asks; 0 turns it off |
| `bufs` | 3 | a third buffer even if the game wants two; 2 turns it off |
| `gamma` | 130 | start gamma times 100 |
| `lazyfinish` | 1 | the CPU does not wait for the chip when swapping buffers |
| `listmax` | 16 | largest list step in KB |
| `scale` | 0 | 1: modes below 640×480 are always stretched |
| `tmus` | 2 | number of texture units reported |
| `rules` | 1 | 0: Glide visible to every program (section 3) |
| `shot` | 0 | diagnostics: every Nth frame to a file |
| `stop`, `from` | 0, 100 | diagnostics: exit after frame `stop`, with the fps since frame `from` in the log |
| `trace` | 0 | diagnostics: frame N to `GLTRACE.BIN` for `voodoo.py` |
| `replay`, `rmode` | 0 | diagnostics: replaying a recorded list (`tests/replay.sh`) |

### Driving a game from the Mac

`glide/tests/game.sh` starts any game with our library, and the steps in `STEER` lead it through its menus (described in `glide/tests/steer.c`). Games read the keyboard through DirectInput, which does not see `keybd_event` in Windows 98. A small VxD of our own (`glide/tests/keyinj.s`) therefore presses the keys through the `VKD_Force_Keys` service. Screenshots come from the buffer that is visible on the screen, and the game is paused while they are taken. In Uprising the keys move the vehicle; the mouse still needs a manual check.

### What is left

- V5: the "3D Driver" settings tab, the installer and `KnownDLLs`.
- `grTexDetailControl` (detail texture) for Carmageddon 2.
- F-16 Multirole Fighter Demo as the next Glide-only game.
