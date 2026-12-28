# Plan: native Glide (games for Voodoo 1, 2 and 3)

24 Dec 2026 · stages V0–V7 done · [Polish version](../docs-pl/43-plan-glide.md)

**Goal.** Games that need a 3dfx card see our chip as a Voodoo 3 and draw with it directly. Games that also have OpenGL or Direct3D use those first.

**Status.** `glide2x.dll`, `glide3x.dll` and `glide.dll` draw on the Tecra without any OpenGL layer. They pass the conformance tests and run seven games and five official 3dfx demos (section 7). Three of the games support only 3dfx cards. The libraries hide from games with another engine. They are installed with the driver and have their own settings page (section 3). `glide2x.ovl` for DOS games (V7) works with three games, straight from Windows and in MS-DOS mode.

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

| File | For | State |
| --- | --- | --- |
| `glide2x.dll` | most games from 1997–1999 | works, 131 functions |
| `glide3x.dll` | later games, such as Diablo II | works, 94 functions and the Voodoo 3 extensions |
| `glide.dll` | the oldest Windows games, such as Pandemonium; a separate interface (2.1.1) that opens the screen and accesses the image differently | works, 131 functions |
| `glide2x.ovl` | DOS games with Glide in a separate file | stage V7 |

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
| 1 | the choice for this game on the "Glide" page (`[games]` in `GLIDE.INI`) | as chosen |
| 2 | the setting "All games" or "No games" (`rules=0`, `rules=2`) | visible or hidden |
| 3 | DOS program | visible |
| 4 | the program imports Glide statically | visible (it cannot start without it) |
| 5 | the program name contains `3dfx`, `glide` or `voodoo` | visible (a separate program for these cards, such as `Carma2_3Dfx.exe`) |
| 6 | the game loads Glide at run time and its files contain Direct3D or OpenGL | hidden |
| 7 | the game loads Glide at run time and has nothing else | visible |

- **Hidden** means that `LoadLibrary` fails, as on a computer without a 3dfx card. `DllMain` refuses, and Windows 98 shows no message box.
- **Detection** scans the EXE and DLL files in the game's directory and its subdirectories once, for Direct3D interface identifiers and the name `opengl32`. It skips 3dfx drivers and DirectX files that lie next to the game. The result goes to the INI file.
- **A Direct3D identifier counts only if the code refers to it.** The old `dxguid.lib` library puts all identifiers into a program, even one without Direct3D (for example `Pandy.exe` from Pandemonium and `sw.dll` from Half-Life).
- **Gap:** a game that imports Glide statically and also has Direct3D picks its own default.

A test program started from game directories on the Tecra (`glide/tests/rules.sh`) got the expected result in all 20 cases, also for `glide3x.dll` and `glide.dll` (DOS programs wait for V7):

| Case | Result | First scan |
| --- | --- | ---: |
| Opposing Force Demo | hidden | 3.7 MB, 91–157 ms |
| Half-Life: Uplink | hidden | 0.8 MB, 18–50 ms |
| Quake 2 Demo, Quake 3 Demo | hidden | under 50 ms |
| Carmageddon 2 Demo | hidden | 3.6 MB, 176 ms |
| program with `3dfx` in its name in the Carmageddon 2 directory | visible | no scan |
| directory without Direct3D and OpenGL | visible | 3 ms |
| static import from the Opposing Force directory | visible | no scan |
| `[games]` entry with a program name or a full path | as the entry says, also with `rules=0` and `rules=2` | no scan |
| `rules=0`, `rules=2` | visible, hidden | – |

```ini
[glide]
rules=1          ; games without an entry below: 1 by the game's files, 0 visible, 2 hidden
[games]
diablo.exe=1     ; 1 visible, 0 hidden; a full path wins over a name
[auto]           ; scan results; delete a line to scan again
```

The "Glide" page in Display Properties sets the same things ([29](29-driver-settings.md), section 6).

**Where the libraries lie.** Many games ship their own `glide2x.dll` from 3dfx, and Windows looks in the program's directory first. Game installers can also overwrite the file in the system directory. The `KnownDLLs` key avoids both: for a library listed there, Windows 98 starts with the system directory and takes the file named in the entry ([Microsoft 151646](https://ftp.zx.net.nz/pub/Patches/ftp.microsoft.com/MISC/KB/en-us/151/646.HTM)). It works at once, without a restart, for imports and for `LoadLibrary`. Tested on the Tecra (`tools/tecra/dlltest/glt.c`):

| Value of the `GLIDE2X` entry | Effect |
| --- | --- |
| `GLIDE2X.DLL` | the file in `SYSTEM`, which a game installer can replace |
| another file name | loads, but a game that later asks for the module `glide2x.dll` does not find it |
| **`SELER\GLIDE2X.DLL`** | the file in `SYSTEM\SELER`, known under the right name |
| full path | fails, because Windows appends it to the system directory |

We use the third one, also for `GLIDE3X` and `GLIDE`. The key does not cover loads with a full path or a name without `.DLL`, so a second copy lies in `SYSTEM` itself. Its version number is 2.99, above that of the 3dfx libraries (2.4 in the Need for Speed II SE demo), so installers that compare versions leave it alone. Carmageddon 2, for example, uses this second copy: with a 3dfx library in its place, the game stops with "Voodoo Rush expected, none detected". The "Glide" page detects such a replacement and shows a "Repair library" button that puts ours back.

**Installer.** `SETUP.EXE` places both copies of each of the three libraries and the registry entries, and keeps a library of another origin from `SYSTEM` in `SELER` with the extension `.OLD`. `SETUP.EXE /u` removes our files and entries and puts the kept libraries back. By hand: `glide/glide.reg` and `glide/unglide.reg`.

**Tests on the Tecra after installation (23 Dec 2026):**

| Test | Result |
| --- | --- |
| Need for Speed II SE with the 3dfx 2.4 libraries next to the program and in `SYSTEM` | our library, 40.4 fps as before |
| Uprising without a library in its directory, static import | our library, the mission is drawn |
| Half-Life: Uplink, Quake 2 Demo, Opposing Force Demo | our OpenGL; Quake 2 at 52.9 fps, the whole `blast2` recording at 32 fps |
| Opposing Force forced to the 3dfx driver on the command line (`-gldrv 3dfxgl.dll`) | Glide is hidden, so the game says the mode is not supported; the settings page can show Glide to it |
| a library of another origin placed in `SYSTEM` after our installation | "Repair library" replaces it, Carmageddon 2 runs (32.0 fps) |
| installing over a read-only library of another origin in `SYSTEM` | ours in place, the other one kept |
| removing and installing again without a restart, with Display Properties open | registry, files and restart tasks correct |
| removing after a game has replaced the library in `SYSTEM` | the game's file stays, ours are gone |
| clean installation and a Windows restart | all files in place, all 15 rule cases as expected |

## 4. Out of scope

- **DOS games with Glide built into the program.** They access Voodoo 1 registers directly and, according to [VOGONS](https://www.vogons.org/viewtopic.php?p=824853), do not work on a real Voodoo 3 either.
- **Destination alpha buffer** with 565 color: the chip has nowhere to store it.
- **The 22-bit output filter** of Voodoo 3, and SLI.

## 5. Sources and structure

```text
game ── glide.dll / glide2x.dll / glide3x.dll ── glide/ (API, state, textures, combiners) ── gl/hw.c ── command lists ── CyberBlade XP
game ── opengl32 ── tridgl.dll (Mesa) ───────────────────────────────────────────────────────┘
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
| **V5** Engine choice (done) | rules from section 3, settings page, installer | Half-Life and Quake 2 stay on OpenGL, a Glide-only game works without settings |
| **V6** Glide 3.x and `glide.dll` (done) | vertex arrays, contexts, Voodoo 3 extensions | 3.x tests and one game |
| **V7** DOS (24 Dec 2026) | `glide2x.ovl`: the same library with a DOS layer | one DOS game and a clean return to Windows |

Since V5 the libraries are installed in the system, so the test scripts put a new build in `SYSTEM\SELER` (`glide/tests/deploy.sh`). A copy in the game's directory has no effect.

## 7. Results (24 Dec 2026)

`make -C glide` builds `glide2x.dll`, `glide3x.dll` and `glide.dll` in `build/`.

### Games and demos

All at 640×480 (except Surf) with default settings, waiting for the 60 Hz screen refresh if the program asks for it. The fps are averages of the game or scene itself, without loading.

| Program | Where Glide comes from | fps | Frame compared with the Voodoo model |
| --- | --- | ---: | --- |
| Need for Speed II SE Demo | 3dfx only | 39 | 0.04% of pixels differ |
| Carmageddon 2 Demo | separate program `Carma2_3Dfx.exe` | 32 | 2.45%, only text and the map, which the game writes straight into the buffer |
| Uprising Demo | 3dfx only | 55–60 | matches except for the cockpit, which the game writes straight into the buffer |
| Opposing Force Demo, `blast2` | the game's `3dfxgl.dll` | 55 (frames 100–500), 35 (whole recording) | 0.02% |
| Pandemonium Demo | 3dfx only, `glide.dll` | 42 | 0.04% |
| Slave Zero Demo | `glide3x.dll`, once Glide is switched on for the game | 69 | 0.06% |
| Diablo II Demo | `glide3x.dll`, once Glide is switched on for the game | 25, the same as with DirectDraw | 0.01% |
| Donut (3dfx demo) | bump mapping with two TMUs | 52 | 0.21% |
| Valley of Ra (3dfx demo) | two textures, shadows | 36 | 2.4%, almost only the 3dfx logo, which the library draws |
| Wizard's Tower (3dfx demo) | transparency, fog | 33 | 2.4%, the logo as above |
| Kitty Hawk (3dfx demo) | `glide3x.dll`, about 4,200 triangles per frame | 22 | no difference |
| Surf (3dfx demo), 1024×768 | separate programs for 2.x and 3.x | 46 in both | 0.01% (3.x version) |

- **From menu to gameplay:** Uprising (Single Player → Play Demo → Training 1; Quickstart does nothing in the demo) and Carmageddon 2. Need for Speed II SE starts directly in the race, and Opposing Force plays a recording.
- **Diablo II and Slave Zero** also have Direct3D, so they see Glide only after it is switched on for them (below).
- **The 3dfx demos** come from the archive at <https://3dfx.retropc.se/artwork.html>. They were made for a gamma of 1.7 as on Voodoo 1. We start at 1.3 like Voodoo 3, so they look dark; `gamma=170` makes them brighter.
- **F-16 Multirole Fighter Demo** is downloaded but not unpacked (old InstallShield format).
- **The seams in the sky** of Valley of Ra are in the demo's texture; the model shows them too.

### Diablo II and Slave Zero: Glide 3.x games

Both were tested from the menu into the game: in Diablo II the camp, the way out to the Blood Moor and a fight, with the map, rain and the "Perspective" option, in Slave Zero the cutscene, the first level and shooting. The image is correct and the chip never needed a reset.

By default Diablo II draws with DirectDraw and Slave Zero with Direct3D, because the rules in section 3 hide Glide from them. After enabling a game on the "Glide" page, one more step is needed, because both keep their own record of which engine to use:

| Game | Programs to enable on the "Glide" page | Then |
| --- | --- | --- |
| Diablo II Demo | `Diablo II.exe` | start it with the `-3dfx` parameter |
| Slave Zero Demo | `EnumVidModes.exe` and `SlaveZero.exe` | run `EnumVidModes.exe` once to list the modes again; the game then picks Glide itself |

- **Diablo II: 25 fps is the game's own limit.** DirectDraw gives the same. A frame has about 7,300 triangles. The demo's video test (`D2VidTst.exe`) shows "3dfx Glide", but choosing it has no effect: the demo saves the choice under the registry key `Diablo II Shareware`, and the game reads the key `Diablo II`.
- **Slave Zero through Direct3D**, that is without switching Glide on, also draws correctly but loads more slowly: about 34 s from start to the first scene, against 13 s with Glide. The original driver (`orig` mode) takes just as long. The main thread spends that time in `DDRAW.DLL`, managing the card's memory (88% of samples).

### Glide 3.x and `glide.dll`

The three libraries share one core: state, textures, combiners and command lists. They differ at the entry:

| Library | What differs from 2.x | File |
| --- | --- | --- |
| `glide3x.dll` | the game defines the vertex layout; there are vertex arrays, clip coordinates and `grGet` queries | `glide/glide3.c` |
| `glide.dll` | another way to open the screen, switching to the graphics card's image, and a fixed pointer to the image instead of a lock | `glide/glide1.c` |

- **3.x vertices** are rewritten to the 2.x layout, so from there they take the tested path. The library divides by w and applies the viewport, as the 3dfx driver does.
- **The extensions** for games are those of the Voodoo 3 driver: chroma range, chroma key in a texture, mirrored wrap, 6666 palette and fog coordinate. We do not report `SURFACE` and `COMMAND_TRANSPORT`, which serve the 3dfx OpenGL driver (probable).
- **The chroma key in a texture** removes texels within the given range before filtering. The chip cannot do this, so such a texture gets an 8888 copy with those texels cleared.
- **The resolution list** contains only modes that fit in 16 MB together with the texture memory.
- **The fixed pointer to the image** is taken once, and the game writes through it whenever it likes. It therefore points to a RAM buffer filled with a pattern, and `grLfbEnd` copies the pixels that differ from the pattern to the card. A pixel equal to the pattern is lost, so the pattern consists of vivid purples, which are rare in game images.

### DOS games: `glide2x.ovl` (V7)

As of 24 Dec 2026 the library draws on the Tecra in MS-DOS mode. Both test games run from the title screen through a mission to a normal exit, and the test images are the same as in Windows.

**How to use it.** Copy `GLIDE2X.OVL` into the game's directory in place of the game's own file, and start the game from Windows like any other. Up to v0.2.8 this needed MS-DOS mode, which still works. Games come with a library for a real Voodoo card, which does not know our chip. The settings and the log are the same as in Windows (`GLIDE.INI`, `GLIDE.LOG`), but the rules from section 3 do not apply: whoever replaced the file has already chosen.

**Structure.** `glide/dos/` compiles the same files as `glide2x.dll` and replaces only what depends on Windows:

| File | Instead of | What it does |
| --- | --- | --- |
| `hw.c` | `gl/hw.c` | finds the card on PCI, switches the engine on, runs command lists from ordinary memory |
| `win.c` | `glide/win.c` | sets a VESA mode through the card's BIOS, divides the card's memory, and restores the previous mode with its contents after the game |
| `w32.c`, `glue.c` | Win32 and the C library | the same function names on top of DPMI and INT 21h |
| `vm.c` | – | a DOS window under Windows: physical addresses, list buffers and PCI (below) |
| `start.c`, `entry.S` | `DllMain` | start on the first call; closes Glide when a game exits without `grSstWinClose` |

`tools/pe2le.py` converts the MinGW DLL into an LE module for DOS/4GW.

**The chip without Windows (certain, checked on the Tecra):**

- **Registers.** Reading SR0B, SR0E = 0x80, SR11 = 0x92 and CR39 bit 0 switch MMIO on. From then on the VGA ports return 0xFF, and the same registers are at BAR1 + 0x3C4, 0x3CE and 0x3D4. MMIO has to be switched off before calling the card's BIOS.
- **The engine** is switched on by CR36 = 0x80. Until then every register from 0x2100 up, including the status registers, reads FFFFFFFF. When idle, 0x2800 reads 84AA8AFF, and A4AA8AFF after 3D work.
- **Command lists** are read by the chip straight from ordinary memory, without the AGP aperture and GART (0x2368 = 0xA0001). The chip bypasses the CPU cache: a list written with ordinary instructions did not run until `WBINVD` pushed it out. The library therefore flushes the cache once and then copies lists with `movntps`, which bypasses the cache.
- **A CPU without SSE** (Pentium II, Celerons up to 533 MHz) has no `movntps`. The library checks this once, at start, and then runs `WBINVD` after every list (see below).
- **Engine reset at start** (since 28 December 2026). After the computer is switched on, the 3D engine holds a random state that no known register sets. In Z mode, triangles with varying depth then drew only their edges and wrote depth 0, until some 3D program in Windows changed it (what exactly does is not known). Zeroing registers and sending the full set of Direct3D values changed nothing; the reset from `gl/hang.c` (CR3A and CR36) fixed it. 0x2C1C and 0x2C20 have to be cleared separately: the chip adds them to Z even though bit 12 of 0x2C00 is off. W mode worked before as well. Certain: right after switching the Tecra on, the previous library got 22–30% of the pixels wrong in t06 and failed t43, while the new one matches the reference to the pixel. A plain restart does not bring the fault back; the power has to be switched off. Whether OpenGL and Glide in Windows are immune when they are the first 3D program after power-on has not been checked.
- **Drawing.** A 2D rectangle, a triangle with Z and a texture, and a buffer flip through 0x216C work as in Windows.
- **Scan line length.** In VESA modes the card's BIOS accepts a line of 2048 bytes (function 4F06), the same as on a Voodoo. The library uses it, because DOS games do not always ask for the length when they lock the image.
- **Write combining.** The settings made by Windows stay in force after it exits: MTRR3 covers all of the card's memory (FC000000, 16 MB). The state after booting straight into DOS has not been checked.
- **Going back.** Once the list has finished: 0x2368 = 0, 0x216C = 0x04000000, MMIO off, and text mode set by the BIOS. The library also switches off the gamma table (SR99 bit 0), which the card's BIOS does not touch: a game that then draws a 16 bpp menu through VESA would get the wrong colours.
- **Returning to Windows** works, also after a long session of tests and games. It failed once, the first time: the screen stayed black although the Windows network answered. The same session repeated in full, and every return after it, worked. The most likely culprit is a keyboard upset by keys injected over the network, not the library ([05](05-testing-on-the-tecra.md)).

**What DOS/4GW requires (certain):** upper-case names such as `_GRSSTWINOPEN@28`, a single flat object, clearing `.bss` ourselves, and masking the FPU exceptions that Watcom leaves enabled. In MS-DOS mode the library also needs ring 0 without paging (no EMM386) and at least a Pentium II; under Windows it needs a CPU with SSE.

**In a DOS window under Windows 98 (28 December 2026).** The game takes the whole screen and draws with the chip just as in MS-DOS mode. The program then runs in ring 3 with paged memory, so a few things are done differently (certain, checked on the Tecra):

- **Who owns the card.** The VESA mode set by the game gives it the whole screen, and the Windows driver switches its MMIO off. The library waits until the registers go silent (FFFFFFFF) and only then switches the engine on. If they still answer after 2 s, it leaves the card alone.
- **Physical addresses of the lists** come from VDS (INT 4Bh, function 8105h), the same service that sound drivers use. Memory is cut into 4 KB pages. The library locks 2 MB and picks pages that are physically next to each other; so far this has given 44 to 128 KB for each of the two list buffers.
- **The cache.** `WBINVD` works only in ring 0. Before the first list the library therefore pushes the buffers out of the cache by writing a larger area twice, and then copies the lists with `movntps`. This cannot be done without SSE, so on a Pentium II under Windows the game is told that there is no card, and MS-DOS mode remains.
- **Giving the card back.** Registers that the Windows driver also sets get their old values back before MMIO is switched off. The driver restores the rest when the screen returns to the desktop.

| Test under Windows | Result |
| --- | --- |
| tests t01–t22, t24–t27, t30–t39, t41–t43 | match the references, apart from the deliberate difference in `t22_d`; 30 images from t01–t16 equal those from MS-DOS mode byte for byte |
| random texture replacements (t40), 14–25 s | the chip never hung |
| 4-pixel triangles, no texture | 985 thousand/s (MS-DOS mode: 999) |
| 16-pixel textured triangles | 469 thousand/s (475) |
| 64-pixel textured triangles | 85.3 thousand/s (85.9) |
| 64-pixel textured and blended triangles | 53.0 thousand/s (53.4) |
| Grand Theft Auto, 3dfx demo from 1997 | menu, city, driving and exit; 512×384 on a 640×480 screen, 22–23 fps |
| Extreme Assault | menus, a mission and exit; 27.5 fps |
| Archimedean Dynasty | works (checked by the user, not measured) |
| Direct3D and OpenGL after a DOS game | `EMPTYTST`: no pixel differs; Quake 3 62.6 fps, 62.8 before |

In GTA the chip almost never kept the CPU waiting (once in 15.7 thousand lists), so it does not set those 22–23 frames. What does, and how fast the game runs in MS-DOS mode, has not been checked.

**Alt+Tab does not work from a DOS game.** Windows 98 does not switch away from DOS programs in VESA modes. A small test program without Glide behaves the same way: Windows shows a message that the graphics application cannot run in a window, and leaves it on the screen. Alt+Tab, Ctrl+Esc and Alt+Enter pressed during t40 did no harm. Ctrl+Alt+Del has not been checked. While the game was drawing, Windows never once sent the notifications about taking the screen away (INT 2Fh, 4001h and 4002h), so the library does not handle them.

After the tests with that message the Tecra hung once, when several such windows were closed at the same time from the Mac. Glide was not running then, and the cause is unknown.

**Pentium II (28 December 2026).** Nothing changed on a Pentium III, because the same code copies the lists. `sse=0` in `GLIDE.INI` forces the Pentium II path on a newer CPU too, and that is how it was measured (Pentium III 847 MHz, triangles from test t23):

| Test | `movntps` | `WBINVD` |
| --- | --- | --- |
| copying an 18 KB list | 29 µs | 152 µs |
| 4-pixel triangles, no texture | 999 thousand/s | 647 thousand/s |
| 16-pixel textured triangles | 475 thousand/s | 350 thousand/s |
| 64-pixel textured triangles | 85.9 thousand/s | 85.3 thousand/s |
| 64-pixel triangles, textured and blended | 53.4 thousand/s | 53.2 thousand/s |
| Archimedean Dynasty, average frame | 6.6 ms | 8.1 ms |
| Extreme Assault, start and first mission | 25.2 fps | 24.8 fps |

Nearly all of the cost of `WBINVD` is loading data back into the cache. Switching the cache off while copying (CR0 bit 30) was three times slower (471 µs). The images of tests t01–t22, t24–t27, t30–t39 and t41–t43 are identical in both modes, and a minute of t40 never hung the chip. In the emulator the library also runs on a CPU without SSE (`emu.py start pentium2`). Nobody has run it on a real Pentium II.

**Results on the Tecra** (MS-DOS mode, 640×480, `glide/dos/run.sh`):

| Test | Result |
| --- | --- |
| tests t01–t22, t24–t27, t30–t39 | match the references, apart from the deliberate difference in `t22_d`; of 83 images, 81 equal those of the Windows library bit for bit, and two from t18 differ in 1 and 4 pixels (the lock pattern, see below) |
| new tests t41–t43 (see below) | no pixel differs |
| random texture replacements (t40), two minutes | 185 thousand replacements, the chip never hung |
| Extreme Assault demo | title, menus, briefing, a mission, exit through the menu; 30 fps, the game's own limit |
| Archimedean Dynasty demo with the 3dfx patch | menu, briefing, combat, exit with code 0; 120–137 fps; may stop by itself (below) |
| a game closed in the middle of a mission (`dos.py kill`) | text mode comes back and the next program works |

**Archimedean Dynasty sometimes stops on a dark screen** between the menu and a mission (seen twice on the Tecra). It then waits forever for an acknowledgement from the keyboard, which can get lost on this laptop. The library cannot prevent this, because the game is not using it at that moment. Pressing Num Lock helps ([05](05-testing-on-the-tecra.md)).

**What the DOS games taught us.** They rely on habits that work on a Voodoo although the Glide manual does not promise them. The fixes are in the shared files, so they apply to Windows too.

- **Reading depth in the middle of a frame.** Extreme Assault does this a dozen or so times per frame to find out whether a light is hidden, and reads only a few pixels each time. We keep the W buffer inverted, so each lock copied all of it with the CPU: 54 ms, which left 1 fps in the cockpit. Now the chip rewrites it with a single inverting copy into a separate buffer, which is reused until the depth changes (t41). The result is 1 lower than the exact code.
- **A lock held for many frames.** The same game takes a pointer to the back buffer once, draws its menus, frames and instruments through it, and never gives it back. Its 2D screens were black because of that. Now whatever the game wrote goes to the card at every buffer swap and before the first triangle of a frame. The address stays valid, even when the game writes after unlocking (t42). A read lock no longer ends a write lock.
- **An address in the card's memory** is handed to a DOS game only after three locks released before a buffer swap. Until then it writes to an intermediate buffer, because only that keeps the order with triangles when a lock lasts longer.
- **Switching the depth mode between Z and W in the middle of a frame.** A Voodoo compares bare codes, so we then rewrite the buffer in place (t43, about 2 ms). Archimedean Dynasty does it once at the start, and none of the Windows games in our logs does it.

The pattern in the intermediate buffer now consists only of vivid purples. A game pixel equal to the pattern is lost, and with random colors that happened a few times in every full-screen image.

**Profile.** `make -C glide/dos prof` builds a library that counts the calls and the time of every Glide function, and `glide/dos/prof.py` reads the counters from the Mac while the game runs.

**The emulator** (`tools/tecra/dos/emu.py`, `make -C glide/dos fake`) has a dummy in place of the chip: it accepts the lists but does not draw them. It is used to check loading, menus and exit before a program goes to the Tecra. Also checked there:

| Test | Result |
| --- | --- |
| a game ends with the Glide window open | text mode and its contents come back |
| no chip | the library reports that there is no card, and the game ends by itself |
| the chip hangs while drawing | the engine is reset after 1 s and drawing continues |
| the chip hangs and the reset does not help | after three attempts the library stops waiting; there is no picture, but the program ends normally |

**Not checked:** MS-DOS mode on the Tecra itself since support for the DOS window was added (in the emulator t01, t03 and t13 pass on a Pentium III and a Pentium II), booting the computer straight into DOS (without Windows first), a real Pentium II, and resetting the engine after a real hang in DOS (it works on an idle chip). The CPU finishes each frame here by waiting for the chip, so it does not work on the next one in the meantime.

The test program runs under the free [DOS/32A](https://github.com/amindlost/dos32a) extender, because the ordinary `DOS4GW.EXE` refuses programs that were not built with the Watcom compiler. The extender is not in the repository.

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
| extreme vertex coordinates: NaN, infinity, 0, 10³⁰ (t39) | 792 tries, the chip never stopped |
| random replacement of textures, palettes and pixels (t40), five runs of 100 s | 2.07 million replacements, the chip never stopped |
| reading the depth buffer through a lock after every change of depth (t41) | same as `grLfbReadRegion`, at most 1 off |
| a write lock held across buffer swaps, with triangles in between, and writing after the unlock (t42) | exactly what the game wrote |
| switching the depth mode between Z and W on a filled buffer (t43) | comparisons and codes as on a Voodoo |
| scenes t01–t22, t24–t27 and t30–t36 through `glide3x.dll`, in window and in clip coordinates | 59 images each, all match except the deliberate difference in `t22_d` |
| the same scenes through `glide.dll` | 59 images, same result |
| our own 3.x tests (t50–t58): arrays and culling, every extension, clip coordinates, queries, saved state | all match |
| our own 2.1.1 tests (t60–t64): fixed write and read pointers, pipeline bypass, switching the image | all match |
| 3dfx test programs (the Glide 2.x and 3.x diagnostic kits) | of 33 common scenes 24 are identical and one differs in 0.02% of the pixels; in 8 the programs themselves draw something different (see below); test 36 opens all 60 combinations of mode and buffers |
| game crash and exit without closing the window (x01, x02) | the next tests run without a restart |

**Deliberate differences from Voodoo 1:** start gamma 1.3 as in the Voodoo 3 driver instead of 1.7 (`t22_d`); fog from the Z coordinate works as in the Voodoo 3 driver (Voodoo 1 does not compute it); in `t04`, 0.08% of the pixels differ, all within 1/16 pixel of a triangle edge.

**The 3dfx test programs** come from the same [archive](https://3dfx.retropc.se/) as the demos and are not in the repository. `glide/tests/sdk.sh` runs them on the Tecra, and `sdkcmp.py` compares the images from the two Glide versions. In eight pairs the programs themselves differ: tests 09, 19, 26 and 31 print other text, 32 shows another scene, the 2.x version of 24 rounds its coordinates to 1/16 pixel, 28 starts the polygon at another vertex, and the 3.x version of 30 reads the color components from the wrong place in the vertex.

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
| Opposing Force, `blast2`, frames 100–500 | 39.4 | 53.8 (55.2 once the hangs were fixed, see below) |
| Valley of Ra | 30 | 36 |
| Carmageddon 2 | 28.1 | 32.1 |

The 3D engine makes the copy, in about 1.9 ms at 640×480.

**List step.** Starting a list costs the CPU about 10 µs. Carmageddon 2 started about 380 per frame and ran at 21.6 fps. The step now grows from 1 to 16 KB while the chip is idle and returns to 1 KB when it is busy: about 30 lists per frame and 28.1 fps with two buffers.

**Space for state changes.** It was larger than the list step, so lists started on a busy chip and the CPU waited for it, about 44 times per frame in Opposing Force. The fix gave 40.1 fps instead of 30.0.

### Chip hangs and their cause

Once the world in Uprising was visible, the chip stopped within the first frames of the mission and took the whole system with it. The first fix, a new list before every texture copy, helped that game, but the whole `blast2` recording in Opposing Force stopped at frame 1102. The lists recorded at both hangs (`glide/hang.c`, `glide/tests/hangdec.py`) could be replayed in a loop and shortened word by word (`glide/replay.c`, `glide/tests/replay.sh`).

**First cause: a triangle after 2D operations (certain).** The chip holds the first triangle after a 2D operation (a copy or a fill) until the 2D engine has nothing left in its queue. It does not hold the register writes that follow that triangle. The triangle is therefore drawn with the state meant for the next ones. Usually this gives a wrong image; when the write turns on the second texture unit (0x2D00 bit 7), the chip stops.

| List | Without protection | With an off-screen triangle after the copies |
| --- | ---: | ---: |
| Uprising: 19 texture copies between triangles | 11 hangs in 45 | 0 in 2000 |
| Opposing Force: 12 copies, then the frame is carried over | 21 hangs in 21 | 0 in 4000 |
| random texture replacement for 20 s (t40) | 5 hangs | 0 |
| 12 small copies and one triangle (`rsyn`) | wrong image 60 in 60 | 0 in 100 |

- **The number of operations matters, not their size.** Each takes the chip about 1.5 µs, and at most two wait in the queue. One copy never caused an error, two did sometimes (2 in 60), and twelve always did. When the chip still has triangles queued that the copy must wait for, one is enough (OpenGL test, [07](07-opengl.md)).
- **A plain gap helps too:** 64 empty list words remove the hangs but not every image error, and 128 remove both.
- **The order is kept in the other direction.** A copy or a fill waits for earlier triangles in the same list, so the image is right. The chip can still stop there, though (see below).

**Second cause: a 2D operation right behind a triangle (certain).** Test t40, run for a minute or more, still stopped once per about 240,000 replacements. The recorded list, replayed in a loop, never stopped until the CPU wrote to the card's memory at the same time, as it does when it puts new textures into the staging buffer. The chip then stops on the second copy of a group, while 3D waits for 2D. With the list cut down to the critical place:

| Between the last triangle and the first copy (CPU writing to the card's memory) | Hangs |
| --- | ---: |
| nothing | 25 in 5600 lists |
| 8–128 empty words | 44 in 4900 |
| an empty 1×1 copy | 5 in 1960 |
| end of the list | 0 in 980 |
| an off-screen triangle | 0 in 433,100 |

- All three ingredients are needed. Triangles alone, copies alone and fills alone do not stop the chip (3620 lists each), and neither does a CPU writing to AGP memory instead of the card (0 in 2.2 million groups of copies).
- The card's PCI retry setting ([33](33-d3d-plan.md)) makes no difference: the chip stops with it on and off.

**Fix.** Every group of 2D operations now has a triangle to the right of the clip window on both sides: before it with the state of the last triangle (`room_2d` in `glide/cb.c`), after it with the state of the next one (`settle`). It draws nothing, takes up to 34 words and does not depend on timing. With it, t40 ran five times for 100 s, 2.07 million replacements in all, and the chip never stopped. The games run as fast as before.

Copies now go into the current list without ending it, and without the two dummy 1×1 copies that the original driver adds. The whole `blast2` recording needs 17 lists per frame instead of 212 in the first version, and runs at 35.0 fps instead of 23.9.

**Reset after a hang.** If a list does not finish within a second, the library writes it to `C:\TRIDTEST\GLHANG.BIN` and resets the engine (sequence in [03](03-win98-driver-analysis.md)). The reset does not take Win16Mutex. In Opposing Force it waited for that lock forever, because Windows held it while waiting for the same chip. In test t40 without the fix, the reset worked 5 times out of 5 and the final image was correct. The reset runs twice with a 2 ms pause: after a single one, the rest of the old list stopped the chip once more (11 times in 15), after two it never did (0 in 44).

The game's own thread can be stuck as well: its GDI or USER call waits together with Windows. A separate thread (`g2_watch` in `glide/hang.c`) therefore watches the chip and resets it after 2 s. It uses only calls that do not need Win16Mutex (checked on the Tecra). In a test where the game thread drew through GDI while the chip was stopped, there were 14 hangs and 14 successful resets, and the system kept running.

**The OpenGL driver had the same two causes (certain, 24 Dec 2026)** and one more: after a copy into a texture whose registers did not change, the chip read the old contents from its cache. Glide never had that one, because the library always writes the registers again after a change (`g2_cb_tex_changed`). The fix in the OpenGL driver is the option `sync2d`, on by default; evidence, games and measurements are in [07](07-opengl.md), section “Textures changed during a frame: `sync2d`”.

### Options

`C:\TRIDTEST\GLIDE.INI`, section `[glide]`:

| Option | Default | Meaning |
| --- | ---: | --- |
| `log` | 0 | log to `C:\TRIDTEST\GLIDE.LOG`, or to `GLIDE3.LOG` when that file is in use |
| `dither` | 0 | dithering as the game asks |
| `vsync` | 1 | waiting for the refresh as the game asks; 0 turns it off |
| `bufs` | 3 | a third buffer even if the game wants two; 2 turns it off |
| `gamma` | 130 | start gamma times 100; without an entry, the 3dfx driver's variables count too: `SST_GAMMA`, `SST_RGAMMA`, `SST_GGAMMA`, `SST_BGAMMA` |
| `lazyfinish` | 1 | the CPU does not wait for the chip when swapping buffers |
| `listmax` | 16 | largest list step in KB |
| `scale` | 0 | 1: modes below 640×480 are always stretched |
| `tmus` | 2 | number of texture units reported |
| `rules` | 1 | who sees Glide: 1 by the game's files, 0 everyone, 2 no one (section 3) |
| `shot` | 0 | diagnostics: every Nth frame to a file |
| `stop`, `from` | 0, 100 | diagnostics: exit after frame `stop`, with the fps since frame `from` in the log |
| `trace` | 0 | diagnostics: frame N to `GLTRACE.BIN` for `voodoo.py` |
| `sse` | 1 | DOS games only: 0 copies command lists as on a CPU without SSE (slower, for testing; under Windows the game is then told that there is no card) |
| `windows` | 1 | DOS games only: 0 switches off running in a DOS window under Windows, leaving MS-DOS mode |
| `replay`, `rmode`, `rscan`, `rsyn` and others | 0 | diagnostics: replaying and shortening a recorded list, described in `glide/replay.c` (`tests/replay.sh`) |

### Driving a game from the Mac

`glide/tests/game.sh` starts any game with our library, and the steps in `STEER` lead it through its menus (described in `glide/tests/steer.c`). Games read the keyboard through DirectInput, which does not see `keybd_event` in Windows 98. A small VxD of our own (`glide/tests/keyinj.s`) therefore presses the keys through the `VKD_Force_Keys` service. Screenshots come from the buffer that is visible on the screen, and the game is paused while they are taken. In Uprising the keys move the vehicle; the mouse still needs a manual check.

`STEER` closes the program after the last step, so it suits measurements. Installers and anything else that may ask a question are driven with `tools/tecra/desk.py` ([05](05-testing-on-the-tecra.md)): it shows the windows with their text and the screen, and the program keeps running.

### What is left

- V7: a run after booting the computer straight into DOS.
- `grTexDetailControl` (detail texture) for Carmageddon 2 and Kitty Hawk.
- F-16 Multirole Fighter Demo as the next Glide-only game.
