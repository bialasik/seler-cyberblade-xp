# Seler Driver for Trident CyberBlade XP

An enhanced Windows 98 graphics driver for the Trident CyberBlade XP (PCI 1023:9910)
in the Toshiba Tecra 8200. It features a custom hardware-accelerated OpenGL implementation
based on Mesa, native Glide libraries for games written for 3dfx Voodoo cards, and an
optimized DirectDraw/Direct3D HAL that extends the original Trident driver. Read the documentation in [English](docs/) or [Polish](docs-pl/).

- **`gl/` – `TRIDGL.DLL`**: hardware OpenGL driver (ICD) built on the Mesa 7.8.2 core. The
  original Toshiba package only has Microsoft's software OpenGL.
- **`hal/` – `TRID9910.DLL`**: DirectDraw/Direct3D HAL proxy. It loads the original HAL
  (`TRI9910O.DLL`) and, in `new` mode, takes over part of the callbacks (Blt, Lock, Flip,
  status; `docs/06`). In Direct3D games it clips triangles that hang the chip, starts drawing while the
  game is still building the frame, loads textures without stopping the chip, skips needless blending
  and shortens the queue of waiting frames ([docs/44](docs/44-nfs3-d3d-plan.md),
  [docs/45](docs/45-gta3-stalls.md), [docs/46](docs/46-direct3d-plan.md)). It also gives the ICD
  access to the chip (`hal/tridicd.h`).
- **`glide/` – `GLIDE2X.DLL`, `GLIDE3X.DLL`, `GLIDE.DLL`**: Glide 2.x, 3.x and 2.1 (for the oldest
  games) drawn directly by the chip, without OpenGL in between.
  Games made for 3dfx cards see a Voodoo 3; games that also have OpenGL or Direct3D see no
  3dfx card and keep using those. Parts of the API layer come from
  [RetroGPU](https://github.com/ranulphus/RetroGPU) (MIT). Design and results:
  [docs/43](docs/43-glide-plan.md).
- **`glide/dos/` – `GLIDE2X.OVL`**: the same library for DOS games. It drives the chip by
  itself, in a full-screen DOS window under Windows 98 or in MS-DOS mode.
- **`cfg/` – `TRIDCFG.DLL`**: "3D Driver" and "Glide" pages in Display Properties (Advanced)
  with the ICD, HAL and Glide settings (`docs/29`).
- **`tools/`**: test bench (agent on the Tecra, `tecractl.py`), benchmark programs, game
  benchmark scripts, analysis tools.
- **Documentation** covers the hardware, the original driver, benchmarks and development
  plans. Start with the [project handover](docs/10-handover.md) or its
  [Polish original](docs-pl/10-przekazanie.md). Document numbers match across languages.
  [CLAUDE.md](CLAUDE.md) contains additional project notes in Polish.

## Benchmark highlights

Test system: Toshiba Tecra 8200 running Windows 98 SE with an **Intel Mobile Pentium III**
(measured at **847 MHz**), an **Intel 815EM** chipset and a Trident CyberBlade XP (AGP 4×).
The full-screen OpenGL tests used triple buffering (`flipbufs=3`) and `lazyfinish=1`.

| Benchmark | Test conditions | Result |
| --- | --- | ---: |
| [Quake III Arena Demo](docs/09-opengl-performance-16bpp.md) | `demo001`, 640×480, 16 bpp, full screen | **61.6 fps** |
| [Quake III Arena Demo](docs/09-opengl-performance-16bpp.md) | `demo001`, 1024×768, 16 bpp, full screen | **29.7 fps** |
| [Quake III Arena Demo](docs/42-opengl-32bpp.md) | `demo001`, 640×480, 32 bpp, 24-bit Z with stencil, full screen | **45.7 fps** |
| [Quake III Arena Demo](docs/42-opengl-32bpp.md) | `demo001`, 1024×768, 32 bpp, 24-bit Z with stencil, full screen | **15.5 fps** |
| [Serious Sam: The First Encounter Demo](docs/09-opengl-performance-16bpp.md) | 80-second intro and demo, 640×480, full screen | **50.3 fps** |
| [Tibia 7.6](docs/11-tibia.md) (DirectDraw with a windowed Direct3D context) | in game on a local YurOTS server, maximised window, 1024×768 16 bpp desktop, **3D engine stretch** on (`scale3d=1`) | **47.9 FPS** |
| [Tibia 7.6](docs/11-tibia.md) | same place, default settings (`scale3d=0`) | **30.8 FPS** |
| [Quake II Demo 3.14](docs/07-opengl.md) | `q2demo1.dm2`, 640×480, windowed, two passes | **51.3 fps** |
| [3DMark 2000 Pro](docs/46-direct3d-plan.md) | Build 340, 1024×768, 16-bit color and Z, triple buffering, default settings and `z16=1` | **1,709 points** |

In the [DirectDraw test](docs/06-new-hal-mode.md) with 1 ms of CPU work per frame,
the new HAL cut frame time in half, from **3.33 ms** with the original driver to **1.66 ms**.
A single Blt call took **1.1–1.2 µs**, down from **8–9 µs**.

### Direct3D games

Measured on the same Tecra. "Without" means without the options named in the second column. The
Unreal Tournament, Carmageddon 2, Half-Life and `texopaque` rows were measured with `maxq=1` in both columns.

| Game | Test conditions | Without | With |
| --- | --- | ---: | ---: |
| [Unreal Tournament](docs/47-unreal-tournament.md) | first 30 s of the intro, 800×600 window, 16 bpp, no memory page locking (`nopagelock=1`, on by default) | 26.4 fps | **35.5 fps** |
| [Unreal Tournament](docs/47-unreal-tournament.md) | the slowest 4 s of the same intro, with about 100 texture uploads per frame | 4 fps | **19–21 fps** |
| [Need for Speed III](docs/44-nfs3-d3d-plan.md) | race start, 1024×768, 16 bpp, default settings (`opaque=1`, `maxq=2`) | 27.5 fps | **29.2 fps** |
| [Need for Speed III](docs/44-nfs3-d3d-plan.md) | same place, **16-bit Z in older games** also on (`z16=1`) | 27.5 fps | **35.9 fps** |
| [Need for Speed III](docs/46-direct3d-plan.md) | same place, `z16=1` in both columns, blending off for opaque textures (`texopaque=1`, off by default) | 35.6 fps | **38.9 fps** |
| [Carmageddon 2 Demo](docs/46-direct3d-plan.md), Direct3D version | race start, 640×480, 16 bpp, `z16=1`, early chip start (`kick=1`, on by default) | 28.6 fps | **38.9 fps** |
| [Half-Life: Uplink](docs/46-direct3d-plan.md) | start of the game, 640×480, 16 bpp, faster texture updates (`texblt=1`, on by default) | 57 fps | **66 fps** |
| [Half-Life: Uplink](docs/46-direct3d-plan.md) | the same with the flashlight on | 44 fps | **59 fps** |
| [GTA III](docs/45-gta3-stalls.md) | one minute of the intro, triangle clipping (`guard=1`, on by default) | 6 chip hangs, 48 s in total | **none** |
| [GTA III](docs/45-gta3-stalls.md) | 8 seconds of the intro, **Smooth texture loading** (`texup=2`, on by default) | 19 hitches | **none** |

The default settings also cut the input lag in full-screen Direct3D games that are limited by the chip,
from about five frames to three. In a test program that shows its frames with `Blt`, as Half-Life does,
the lag went from 126 to 76 ms at 25 ms per frame. For games that use `Flip` the figure is calculated from the number
of waiting frames. Need for Speed III goes back to 32-bit colour at every start, so choose 1024×768×16
in its graphics menu to get these speeds. GTA III was tested in the intro and on a short walk to
the edge of the city, where it runs at about 19 fps at 640×480×16, not in longer play.

### Games for 3dfx Voodoo cards

These programs were tested on the Tecra with default settings at 640×480 (Surf at 1024×768) and a
60 Hz display refresh. The numbers are averages of the game or scene itself, without loading.

| Program | Library | fps |
| --- | --- | ---: |
| Slave Zero Demo, with Glide switched on for it (it picks Direct3D by default) | `GLIDE3X.DLL` | 69 |
| Uprising Demo (3dfx only) | `GLIDE2X.DLL` | 55–60 |
| Pandemonium Demo (3dfx only) | `GLIDE.DLL` | 42 |
| Need for Speed II SE Demo (3dfx only) | `GLIDE2X.DLL` | 39 |
| Opposing Force Demo, `blast2`, with its 3dfx driver (it picks OpenGL by default) | `GLIDE2X.DLL` | 35 |
| Carmageddon 2 Demo, 3dfx version | `GLIDE2X.DLL` | 32 |
| Diablo II Demo, with Glide switched on for it (it picks DirectDraw by default) | `GLIDE3X.DLL` | 25, the game's own limit |
| 3dfx demos Donut, Valley of Ra, Wizard's Tower | `GLIDE2X.DLL` | 52, 36, 33 |
| 3dfx demo Surf, 1024×768 | `GLIDE3X.DLL` | 46 |
| 3dfx demo Kitty Hawk | `GLIDE3X.DLL` | 22 |
| Archimedean Dynasty Demo, 3dfx version (DOS) | `GLIDE2X.OVL` | 120–137 |
| Extreme Assault Demo, 3dfx version (DOS) | `GLIDE2X.OVL` | 30, the game's own limit |
| Grand Theft Auto Demo, 3dfx version (DOS) | `GLIDE2X.OVL` | 22–23 |

[How to switch Diablo II and Slave Zero to Glide](docs/43-glide-plan.md#diablo-ii-and-slave-zero-glide-3x-games).
DOS games need a copy of `GLIDE2X.OVL` in the game's folder and then start from Windows; only games
that keep Glide in a separate file work. Up to v0.2.8 they need MS-DOS mode. Alt+Tab does not work
in them. If Archimedean Dynasty stops on a dark screen between the menu and
a mission, press Num Lock. Test images, limits and design: [docs/43](docs/43-glide-plan.md).

## Recent changes

- **v0.2.9**: DOS games for 3dfx cards now start straight from Windows 98, without going to MS-DOS mode. Only the library for
  DOS games (`GLIDE2X.OVL`) changes; the Windows files work as in v0.2.8. Tried with the demos of Grand Theft Auto, Extreme
  Assault and Archimedean Dynasty. It needs a CPU with SSE (Pentium III); on older ones the games still need MS-DOS mode. Alt+Tab
  does not work in these games. Setup does not install this file: copy `DOS\GLIDE2X.OVL` from the ZIP to each DOS game again
  ([docs/43](docs/43-glide-plan.md#dos-games-glide2xovl-v7)).
- **v0.2.8**: Changes only the library for DOS games (`GLIDE2X.OVL`); the Windows files work as in v0.2.7. It fixes a drawing
  fault: if no 3D program had run in Windows since the computer was switched on, games that use a Z buffer could draw only
  the edges of triangles. The library now resets the 3D engine when it starts. It also no longer needs SSE, so it should run on a
  Pentium II, though so far this has been tried only in an emulator. Speed on a Pentium III is unchanged. Setup does not install this
  file: copy `DOS\GLIDE2X.OVL` from the ZIP to each DOS game again ([docs/43](docs/43-glide-plan.md#dos-games-glide2xovl-v7)).
- **v0.2.7**: Direct3D scenes with many triangles are slightly faster when the graphics chip is the limit. The driver
  no longer sends the chip triangles that cover no pixel, because they are off the screen or fall between pixels. The image
  does not change. 3DMark 2000 Helicopter High goes from 10.1 to 10.5 fps, the other five game tests are 0–2% faster, and the
  score goes from 1,689 to 1,709 points. In games limited by the CPU, such as GTA III, nothing changes: the check turns itself off
  there. The setting is `dropempty` in `HAL.INI`, on by default. OpenGL and Glide are the same as in v0.2.6
  ([docs/48](docs/48-helicopter-plan.md)).
- **v0.2.6**: Fixes three problems found in Unreal Tournament. All three also occur with the original driver, and the
  fixes work in every game and are on by default. The dark square around the crosshair is gone: the chip darkened
  the picture by one step under the black background of such images, so lights and explosions drawn the same way
  can look better in dark places too (`blendfix`). The 1-pixel frame at the top and left edge of the screen is gone (`edgefix`). The intro is
  faster, at its slowest point 19–21 instead of 4 fps, because Windows no longer locks memory pages for each texture that a game
  copies to the card (`nopagelock`). The **3D Driver** page has four new checkboxes, for `kick`,
  `texblt`, `alphazero` and `texopaque`. The 3DMark 2000 score
  stays practically the same (1,689 points, 1,693 before). OpenGL and Glide are the same as in v0.2.5
  ([docs/47](docs/47-unreal-tournament.md)).
- **v0.2.5**: Fixes a slowdown in Direct3D games with very long frames when `maxq=1` is entered by hand
  in `HAL.INI`. The driver counted command lists instead of frames, so the CPU waited until the chip had
  drawn almost the whole frame it had just received. At the edge of the city in GTA III, 640×480×16, the
  frame rate goes from 13.8 to 19.4 fps. The default `maxq=2` did not have this problem, and its
  3DMark 2000 score stays the same (1,693 points, 1,692 before). OpenGL and Glide are the same as in v0.2.4. Correction to v0.2.4: its notes said
  that the texture hitches in GTA III were measured in play, but that was a later part of the intro
  ([docs/46](docs/46-direct3d-plan.md)).
- **v0.2.4**: Several Direct3D games are faster with default settings. Half-Life: Uplink goes from 57 to
  66 fps (from 44 to 59 fps with the flashlight on), and Carmageddon 2 from 29 to 39 fps. The chip now starts
  drawing while the game is still building the frame (`kick`), textures are loaded without
  stopping the chip (`texblt`, and `texup` is now on by default), and fully transparent pixels are
  skipped (`alphazero`). The short hitches when GTA III loads textures are almost gone, now also in the
  later part of the intro. **Lower input lag** now also works in games that show their frames with `Blt`, such
  as Half-Life. The 3DMark 2000 score goes from 1,668 to 1,692 points. A new option, off by default, makes Need for Speed III about 5–10% faster and changes some
  pixels by one colour level (`texopaque=1`). The image is otherwise unchanged. OpenGL and Glide are the same as in
  v0.2.3 ([docs/46](docs/46-direct3d-plan.md), [settings](#directdraw-and-direct3d)).
- **v0.2.3**: Two of the Direct3D options from v0.2.2 are now on by default. `opaque` skips blending
  where it changes nothing in the image, and it now turns itself off in games where that gains nothing.
  `maxq=2` lets fewer finished frames wait for the chip, so controls respond sooner; it keeps the
  3DMark 2000 score at 1,668 points. The **3D Driver** page has checkboxes for these two and for `texup`
  and `z16`, which stay off by default. Changes to them work from the next game start, without
  restarting Windows ([docs/44](docs/44-nfs3-d3d-plan.md),
  [settings](#directdraw-and-direct3d)).
- **v0.2.2**: The freezes of about five seconds in the GTA III intro are gone. The chip hangs on
  Direct3D triangles that reach far beyond the screen, and the original driver then waits and resets
  it. The driver now clips such triangles first (`guard`, on by default, for every game): in one minute
  of the intro the chip hung 6 times before and not once now. Longer play in the city is not tested yet
  ([docs/45](docs/45-gta3-stalls.md)). There are also four new Direct3D options, off by default: `texup`
  removes the short hitches when GTA III loads textures during play, and `z16`, `maxq` and `opaque`
  make Need for Speed III faster and more responsive: 27.5 → 35.8 fps at the start of a race at
  1024×768×16 with all three ([docs/44](docs/44-nfs3-d3d-plan.md)). See
  [DirectDraw and Direct3D settings](#directdraw-and-direct3d).
- **v0.2.1**: The driver no longer writes logs to the disk in normal use. The OpenGL log is now off by
  default; before, every OpenGL game added to `TRIDGL.LOG`. The DirectDraw/Direct3D HAL no longer adds
  a line to `C:\TRIDHAL.LOG` each time a program starts DirectDraw; it records only a start error. To
  look for a problem, tick **Log to TRIDGL.LOG** or put `log=1` under `[hal]` in `HAL.INI`
  ([docs/29](docs/29-driver-settings.md)). Speed and images are unchanged.
- **v0.2.0**: Windows now shows the driver as **Seler Driver v0.2.0 for Cyberblade XP** instead of
  "Trident CyberBlade XP (22)", in Device Manager and in Display Properties. The version in the name
  tells you which release is installed. `SETUP.EXE /u` puts the old name back.
- **v0.1.15**: The OpenGL driver now resets the chip if it ever stops on a command list. The game and
  Windows carry on after about 0.4 s; before, a stopped chip blocked all of Windows and needed the
  power button. This is a safety net, because v0.1.14 already removed the known cause: tests that
  hang the chip twice a second without that fix now pass 2.6 million texture changes without a hang.
  Two crashes in `TRIDGL.DLL` are fixed as well: when a program ended without closing OpenGL, and when
  a DOS program started while a game was changing textures. Speed is unchanged
  ([docs/07](docs/07-opengl.md#resetting-the-chip-after-a-hang-hangreset-24-dec-2026)).
- **v0.1.14**: OpenGL games that change textures in the middle of a frame no longer get wrong
  triangles, and the chip no longer hangs on them. Quake 2 with multitexture (`sgis=1`) used to hang in
  one run out of three, which blocks all of Windows, and drew dark patches on floors and ceilings when
  shooting. Now it passes every run and the patches are gone. The fix is on by default (**Safe texture
  copies**, `sync2d=1`) and does not change the speed
  ([docs/07](docs/07-opengl.md#textures-changed-during-a-frame-sync2d-24-dec-2026)).
- **v0.1.13**: DOS games for 3dfx cards run too, if they keep Glide in a separate file. Put
  `DOS\GLIDE2X.OVL` from the ZIP in the game's folder in place of its own file, and start the game in
  MS-DOS mode. Archimedean Dynasty runs at 120–137 fps and Extreme Assault at 30 fps, the game's own
  limit. Windows games for 3dfx cards are as fast as before
  ([docs/43](docs/43-glide-plan.md#dos-games-glide2xovl-v7)).
- **v0.1.12**: Glide 3.x is now tested with two games. The Slave Zero demo runs at 69 fps and the
  Diablo II demo at 25 fps, which is the game's own limit. Both also have Direct3D, so they use
  Glide only after you enable it for them ([how](docs/43-glide-plan.md#diablo-ii-and-slave-zero-glide-3x-games)).
  The Glide log (`log=1`) no longer repeats the same message thousands of times. Speed and
  images are the same as in v0.1.11.
- **v0.1.11**: Games written for 3dfx Voodoo cards now run. Three native libraries for Glide 2.x,
  3.x and 2.1 draw directly on the chip. A game made only for 3dfx cards finds a Voodoo 3 and needs
  no setup; a game that also has OpenGL or Direct3D keeps using those. The new **Glide** settings
  page changes this for each game and repairs the libraries when a game installer has replaced
  them. Need for Speed II SE, Uprising, Pandemonium and Carmageddon 2 run at 32–60 fps in 640×480.
  DOS games are not supported yet ([docs/43](docs/43-glide-plan.md)).
- **v0.1.10**: The chip now draws OpenGL in 32 bpp too, in a window and in full screen, with a
  24-bit Z buffer and stencil or a 16-bit Z buffer. Until now the CPU drew every 32 bpp window.
  32 bpp stays slower than 16 bpp because the memory bus has to carry twice as many bytes. Two
  new options trade Z precision for speed: `z16=1` and `zslice=8`
  ([docs/42](docs/42-opengl-32bpp.md)). Stippled and smoothed lines with a 16-bit Z buffer no
  longer read and write DOS memory.
- **v0.1.9**: OpenGL draws large triangles with a rotated texture in vertical strips
  (`texstrip=1`, on by default). The chip's texture cache is small, so a texture that runs
  across the screen rows was fetched again on every row. GLExcess at 1024×768: scene 11
  12 → 31 fps, scene 12 26 → 33 fps, scene 1 28 → 33 fps. Quake 3 speed is unchanged with the
  default setting ([docs/41](docs/41-texture-strips-plan.md)). New measurements show that both
  pixel pipelines are fully used and that the memory bus is 64-bit
  ([docs/40](docs/40-pipelines-and-memory-bus.md)).
- **v0.1.8**: Quake 3 in full screen is no longer too dark after a Direct3D program was killed
  or crashed. The original HAL left a flag set that kept the hi-color gamma table off until
  Windows restarted ([docs/09](docs/09-opengl-performance-16bpp.md)). The Serious Sam menu no
  longer stalls for up to a second at a time and now runs at a steady 14.9 ms per frame.
- **v0.1.7**: New **3D engine stretch** option (`scale3d`, off by default). DirectDraw stretches
  without a color key are drawn as one textured triangle on the 3D engine: 2.6 ms instead of
  13.3 ms for Tibia's 480×352 → 788×577 view, and Tibia 7.6 in game goes from 30.8 to 47.9 FPS.
  The HAL also stops counting the Direct3D contexts of killed programs, which slowed every
  later windowed Direct3D game until restart ([docs/11](docs/11-tibia.md)).
- **v0.1.6**: DirectDraw copies and fills while a windowed Direct3D context exists go through
  the HAL's own code and write queue (`win2d`), and the queue limit follows an estimate of the
  chip's work (`qmax`). Tibia 7.6 in game: 15.8 → 30.9 FPS.
- **v0.1.3–v0.1.5**: DirectDraw stretching by the chip at any aspect ratio, color-keyed
  stretches and raster operations, in 8, 16 and 32 bpp. Tibia 7.6 menu in a 708×502 window:
  3.6 → 46.1 FPS.
- **v0.1.2**: The second texture unit picks mipmap levels correctly (Quake 3 sky); speed
  unchanged ([docs/38](docs/38-second-texture-unit.md)).

## Requirements

- Toshiba Tecra 8200 (Trident CyberBlade XP, revision 0x63), Windows 98 SE.
- The Toshiba display driver 6.50.6046 (`TRID22.INF`). The original
  [Toshiba package](vendor/t820vid8.exe) provides the `.drv`, VxDs and original HAL.
  Release ZIPs include this package starting with `v0.1.2-rc.2`.
- A Pentium II or later, by the code; only a Pentium III has been tested. OpenGL is faster on a CPU with SSE
  (Pentium III), and DOS games for 3dfx cards need SSE to start from Windows.

## Building (macOS/Linux)

MinGW-w64 i686: `brew install mingw-w64` (or the `gcc-mingw-w64-i686` package on Linux),
Python 3, GNU make. The scripts need bash (Linux, macOS, WSL on Windows).

- HAL: `cd hal && make` → `hal/build/trid9910.dll`, checked for Win98 compatibility by
  `tools/pe9x.py`. Details: [docs/04-building-for-win98.md](docs/04-building-for-win98.md).
- ICD: `scripts/fetch-mesa.sh` (Mesa 7.8.2 sources into `work/ext/`), then `cd gl && make` →
  `gl/build/tridgl.dll`, checked by `tools/pe9x.py check-icd`. Results:
  [docs/07-opengl.md](docs/07-opengl.md),
  [16 bpp performance and Quake 3 profiling](docs/09-opengl-performance-16bpp.md).
- Glide: `cd glide && make` → `glide2x.dll`, `glide3x.dll` and `glide.dll` in `glide/build/`,
  checked by `tools/pe9x.py`.
- Glide for DOS games: `cd glide/dos && make` → `glide/dos/build/GLIDE2X.OVL`.
- Settings pages: `cd cfg && make` → `cfg/build/tridcfg.dll`.

## Release packages

Download the driver ZIP and its SHA-256 checksum from [Releases](https://github.com/bialasik/seler-cyberblade-xp/releases).
Extract the entire ZIP and run `SETUP.EXE`. Keep `T820VID8.EXE` beside it so setup can
install the original driver if needed. Keep the extracted folder until installation finishes.
Setup also installs the Glide libraries and both settings pages, and names the display adapter
"Seler Driver" with the version. `SETUP.EXE /u` removes the driver and puts back the old name and the
Glide libraries that were in `C:\WINDOWS\SYSTEM` before. The library for DOS games
is in the `DOS` folder; setup does not install it, you copy it to each game yourself.

Pushing a version tag such as `v1.2.3` triggers GitHub Actions. It builds the HAL, ICD, Glide
libraries, settings pages and installer from that tag, checks the Win98 binaries, then publishes
the ZIP and checksum. Tags such as `v1.2.3-rc.1` create prereleases.
For a local package, build the DLLs as above, run `make -C setup VERSION=v1.2.3`, then
`bash scripts/package.sh v1.2.3`. Output goes to `dist/`.

## Manual installation on Windows 98

1. In `C:\WINDOWS\SYSTEM`, rename the original `TRID9910.DLL` to `TRI9910O.DLL` and copy
   `TRID9910.DLL`, `TRIDGL.DLL` and `TRIDCFG.DLL` from this project there.
2. Create `C:\TRIDTEST\HAL.INI` with the lines `[hal]` and `mode=new` (without this file
   the proxy behaves like the original, `mode=orig`).
3. Register the ICD: `regedit /s gl\tridgl.reg`. `gl\untridgl.reg` removes the entry and
   restores Microsoft's software OpenGL.
4. Settings pages: `regedit /s cfg\tridcfg.reg` (uses the `Display\0001` key, as on the Tecra 8200;
   `cfg\untridcfg.reg` removes it).
5. Glide: create `C:\WINDOWS\SYSTEM\SELER`, copy `GLIDE2X.DLL`, `GLIDE3X.DLL` and `GLIDE.DLL`
   there and to `C:\WINDOWS\SYSTEM`, then `regedit /s glide\glide.reg`. Windows then loads the
   libraries from `SELER` instead of copies that came with a game. `glide\unglide.reg` removes
   the entries.
6. ICD settings go in `C:\TRIDTEST\TRIDGL.INI` (`[gl]` section, see `docs/29`). Restart
   Windows.

To go back to the original driver: restore `TRI9910O.DLL` as `TRID9910.DLL` and remove the
ICD entry.

## Driver settings

Open **Display Properties → Settings → Advanced**, pages **3D Driver** and **Glide**. The tables
show the checkbox states and values selected by **Defaults**. Click **Apply** to save changes.
Restart the game for OpenGL and Glide changes and for **3D engine stretch**, **Smooth texture loading**,
**Lower input lag**, **Skip needless blending** and **16-bit Z in older games**. Restart Windows for
other DirectDraw, Direct3D or PCI changes.

### OpenGL

These settings use the `[gl]` section of `C:\TRIDTEST\TRIDGL.INI`.

| Setting | Default | What it does |
|---|---|---|
| Guard band | On (`guard=1`) | Lets the GPU handle triangles that extend just beyond the screen. This saves CPU work and can slightly change interpolation near the edges. |
| Sky after world | On (`bgdefer=1`) | Draws the sky after the scenery so the GPU can skip hidden areas. Some pixels may differ slightly in colour. |
| Sprite scissor | On (`alphaclip=2`) | Limits drawing to a rectangle around the visible part of large sprites. This saves work on transparent borders and can slightly change colour rounding. |
| Mipmap LOD fix | On (`lodfix=1`) | Corrects the thresholds the GPU uses to switch texture detail levels as objects recede. |
| Hardware dithering | Off (`dither=0`) | Reduces colour banding in 16-bit display modes by adding a fine pattern. Disables some rendering optimizations. |
| 32-bit textures | Off (`tex32=0`) | Uses 32-bit colour when the game leaves the texture format unspecified. Improves colour precision at the cost of video memory and speed. |
| Dynamic light clipping | On (`sqclip=1`) | Clips dynamic lighting to the area covered by the light texture. |
| Skip zero alpha | On (`alphazero=1`) | Skips fully transparent pixels when blending would leave the image unchanged. |
| Early clear | On (`earlyclear=1`) | Sends buffer clears to the GPU immediately so it can start while the CPU prepares drawing commands. |
| Staged texture updates | On (`texstage=1`) | Queues a copy when updating a texture the GPU is still using, reducing CPU waits. |
| Safe texture copies | On (`sync2d=1`) | Keeps the drawing order when a game changes textures in the middle of a frame. Without it a triangle can get the wrong or an old texture, and with two textures at once the GPU sometimes hangs. Speed stays the same. |
| AGP texture overflow | On (`agptex=1`) | Stores additional textures in AGP memory when video memory fills up, keeping existing textures resident. In 32 bpp textures go to AGP memory first, which leaves more video memory bandwidth for drawing. |
| Fast glFinish | On (`lazyfinish=1`) | Lets the CPU continue before the GPU finishes. Turn this off for games that require standard OpenGL `glFinish` synchronization. |
| Full-screen page flip | On (`flip=1`) | Displays a completed frame by switching buffers, saving a full-screen copy. |
| Triple buffering | On (`flipbufs=3`) | With page flipping, allows the next frame to start while a display switch is pending. Uses extra video memory. Off selects two buffers (`flipbufs=2`). |
| GL_SGIS_multitexture | Off (`sgis=0`) | Advertises the older SGIS multitexture extension for games such as Quake II 3.14. Enabling it can reduce performance. |
| Log to TRIDGL.LOG | Off (`log=0`) | Writes OpenGL diagnostics to `C:\TRIDTEST\TRIDGL.LOG`. Off, so that normal use does not write to the disk; turn it on only to look for a problem. |

Four more `[gl]` parameters have no checkbox. [docs/29](docs/29-driver-settings.md) lists all of
them, including diagnostic ones.

| Parameter | Default | What it does |
|---|---|---|
| `hangreset` | 1 | Watches the GPU and resets it when it stops on a command list of the OpenGL driver, so the game and Windows carry on. Each reset adds a line to `C:\TRIDTEST\GLHANG.TXT`. With default settings this should never happen, so if the file appears, please report it. `0` turns the reset off. |
| `texstrip` | 1 | Draws large triangles with a rotated texture in vertical strips that fit the texture cache. `1` covers triangles with one texture and leaves the Z buffer unchanged; up to about 1% of pixels change, almost all by one colour level. `2` also covers two textures: Quake 3 at 1024×768 with `r_picmip 0` goes from 27.8 to 28.8 fps, but single pixels can get a slightly wrong depth. `0` turns it off. |
| `z16` | 0 | `1` offers only 16-bit Z buffers in 32 bpp. This is the fastest 32 bpp mode: Quake 3 at 1024×768 goes from 15.5 to 21.3 fps. There is no stencil buffer, and Z precision drops to that of 16 bpp modes. |
| `zslice` | 0 | `2`, `4`, `8` or `16`: clears a 24-bit Z buffer for real only once in that many frames. With `8`, Quake 3 at 1024×768 in 32 bpp goes from 15.5 to 16.5 fps. It costs 1–4 of the 24 Z bits. |

### DirectDraw and Direct3D

In `C:\TRIDTEST\HAL.INI`, **New HAL** uses `[hal]` and the other HAL options use
`[new]`. Setup selects `mode=new` on a fresh install. If the mode entry is missing,
the driver falls back to `mode=orig`. **PCI retry off** uses the Trident registry key.

| Setting | Default | What it does |
|---|---|---|
| New HAL (mode new) | On (`mode=new`) | Enables Seler's DirectDraw functions and GPU access for OpenGL. Turning it off selects the original Trident HAL and software OpenGL. |
| Disable vsync | Off (`novsync=0`) | Allows flips without waiting for the display refresh. Can raise frame rates and cause tearing. Requires **Own Flip**. |
| Own Blt | On (`blt=1`) | Uses Seler's DirectDraw code for surface copies and fills. |
| Own Lock | On (`lock=1`) | Reduces GPU waits when the CPU requests access to a surface. |
| Own Flip | On (`flip=1`) | Uses Seler's buffer switching for DirectDraw surfaces without an active Direct3D context. |
| Own status calls | On (`status=1`) | Uses Seler's checks for completion of copy and flip operations. |
| Blt write queue | On (`queue=1`) | Queues the next copy or fill while the GPU works on the previous one. |
| 3D engine stretch | Off (`scale3d=0`) | Draws DirectDraw stretches without a color key as one textured triangle on the 3D engine instead of many 2D copies. Requires **Own Blt**. Takes effect at the next game start. Tibia 7.6 in game: 30.8 → 47.9 FPS. The image matches the 2D stretch pixel for pixel in all tests. |
| Smooth texture loading | On (`texup=2`) | Loads Direct3D textures during the game (DirectX 7 and 8) without stopping the chip, even while it is drawing. GTA III: 19 → 0 hitches in 8 seconds of the intro. The 3DMark 2000 score stays the same. `texup=1`, entered by hand, copies only once the chip has finished. If a texture looks wrong or a game stops for a few seconds, turn this off; that also turns off **Smooth Blt textures** and **Opaque textures unblended**. |
| Smooth Blt textures | On (`texblt=1`) | Loads textures that a game sends with `Blt` (DirectX 5–7) without stopping the chip. Requires **Smooth texture loading**. Half-Life: Uplink: 57 → 66 fps. |
| Early chip start | On (`kick=1`) | Starts the chip while the game is still building the frame, if the game waits for the chip during the frame. In other games it turns itself off. Carmageddon 2: 28.6 → 38.9 fps. |
| Lower input lag | On (`maxq=2`) | Limits how many full-screen Direct3D frames wait for the chip: from about five frames of input lag to three, with no loss of speed in the 3DMark 2000 score. Also works in games that show their frames with `Blt`, such as Half-Life, unless they use a Clipper. `maxq=1`, entered by hand, cuts it to two frames but costs 2–5% in CPU-limited 3DMark tests. |
| Skip needless blending | On (`opaque=1`) | Turns off Direct3D blending for fully opaque untextured triangles, where it changes nothing in the image. Need for Speed III at 1024×768 (with the options above and below): 33.8 → 35.8 fps in 16-bit colour, 19.0 → 20.5 fps in 32-bit. In games where this gains nothing the check turns itself off and tries again every 128 frames. |
| Skip zero alpha | On (`alphazero=1`) | Skips fully transparent pixels when blending, which leaves the image unchanged. 3DMark 2000 Helicopter: about 3% faster; no difference in the other games measured. |
| Opaque textures unblended | Off (`texopaque=0`) | Turns blending off for textures without a single transparent point. Need for Speed III at 1024×768×16 with `z16=1`: 35.6 → 38.9 fps. Some pixels change by one colour level. Requires **Smooth texture loading**, **Own Blt** and **Own Lock**. |
| 16-bit Z in older games | Off (`z16=0`) | Reports only a 16-bit Z buffer to DirectX 5 and older games, which otherwise pick the deepest one. Need for Speed III at 1024×768×16: 27.5 → 33.6 fps. Distant surfaces may flicker. DirectX 6 and newer games are not affected. |
| Windowed D3D (E1) | Off (`e1=0`) | Experimental. Reduces pipeline flushes in windowed Direct3D. Switching to DOS is untested. |
| AGP textures WC | Off (`agpwc=0`) | Experimental. Enables write combining for faster CPU uploads to AGP texture memory. Requires `TRIDMSR.VXD`, which the release ZIP does not include. |
| PCI retry off | Off (`PCIRetryOff` absent) | Disables PCI retries to speed up CPU writes to video memory. Enabling it sets `PCIRetryOff` to `1` under the display driver's `tConfig` key. |

### Glide

The **Glide** page writes `C:\TRIDTEST\GLIDE.INI`. **Show a Voodoo 3 to** decides which games find
a 3dfx card:

| Setting | `[glide]` entry | What it does |
|---|---|---|
| Games without OpenGL and Direct3D (default) | `rules=1` | A game that has OpenGL or Direct3D in its files sees no 3dfx card and picks one of those. A game made only for Glide finds a Voodoo 3. |
| All games | `rules=0` | Every game finds a Voodoo 3. |
| No games | `rules=2` | No game finds a 3dfx card. |

The list shows the programs that have looked for Glide, what they got and why. **Show Glide** and
**Hide Glide** for the selected game win over the setting above; **Add...** adds a game before its
first start, and **Remove** makes the driver check its files again.

Some game installers replace `GLIDE2X.DLL`, `GLIDE3X.DLL` or `GLIDE.DLL` in the system folder, and
other games then find no 3dfx card. The page detects this and shows a **Repair library** button that
puts the driver's file back.

| Setting | Default | What it does |
|---|---|---|
| Vsync | On (`vsync=1`) | Waits for the screen refresh when the game asks for it. |
| Triple buffering | On (`bufs=3`) | Starts the next frame without waiting for the screen to switch. Need for Speed II SE: 28.6 → 40.4 fps. |
| Hardware dithering | Off (`dither=0`) | Uses a fine pattern instead of colour banding when the game asks for it. |
| Log to GLIDE.LOG | Off (`log=0`) | Writes diagnostics to `C:\TRIDTEST\GLIDE.LOG`. |
| Gamma | 1.3 (`gamma=130`) | Brightness curve at the start of a game, as in the Voodoo 3 driver. The 3dfx demos look better at 1.7. Without this entry the 3dfx variable `SST_GAMMA` works too. |

### Other HAL.INI parameters

These `[new]` entries in `C:\TRIDTEST\HAL.INI` have no checkbox. They take effect at the next
game start. [docs/29](docs/29-driver-settings.md) lists every parameter, including diagnostic
ones.

| Parameter | Default | What it does |
|---|---|---|
| `blendfix` | 1 | Removes the dark square around crosshairs, lights and explosions in Direct3D games that draw them with a black background, such as Unreal Tournament. |
| `edgefix` | 1 | Draws the first row and column of the screen in Direct3D games that start their triangles a tiny fraction of a pixel inside it, such as Unreal Tournament. |
| `dropempty` | 1 | Skips Direct3D triangles that cover no pixel, because they are off the screen or fall between pixels. The image does not change. 3DMark 2000 Helicopter High: 10.1 → 10.5 fps. In games where the CPU is the limit the check turns itself off and tries again every 128 frames. |
| `nopagelock` | 1 | Stops Windows from locking memory pages for every `Blt` from system memory; the CPU does the copying here, so no lock is needed. Works for DirectDraw and Direct3D games. |
| `win2d` | 1 | With one windowed Direct3D context in the program (Tibia 7.6 in game), DirectDraw copies and fills go through Seler's code and the write queue instead of the original driver. Requires **Blt write queue**. Main part of the Tibia 7.6 gain from 15.8 to 26.4 FPS. |
| `qmax` | 6000 | Write queue limit in thousands of work units; 6000 is about 14 ms of GPU work, allowed range 500–12000. Higher values gained under 1% in Tibia and lengthen the longest wait for Lock and Windows drawing. |
| `qold` | 0 | 1 selects the older queue cost model, for comparisons (limit capped at 6000). |

## Test bench (Tecra on the local network)

Agent: `cd tools/tecra/agent && make` → `build/tagent.exe`; test programs:
`cd tools/tecra/bench && make` → `build/ddtest.exe`, `build/d3dbench.exe`,
`build/engtest.exe`, `build/fliptest.exe`, `build/glbench.exe` and others. Control from the
Mac: `python3 -I tools/tecra/tecractl.py --help` (first `init --mac-ip …`, then
`serve-agent`). Description: [docs/05-testing-on-the-tecra.md](docs/05-testing-on-the-tecra.md).

Game scripts run a benchmark on the Tecra and fetch the results:
`tools/tecra/q3/q3run.sh` (Quake 3 timedemo), `tools/tecra/ss/ssrun.sh` and `ssmenu.sh`
(Serious Sam demos and menu), `tools/tecra/tibia/t76run.sh` (Tibia 7.6 with a local YurOTS
server: start, log in, measure, stop), and scripts for Quake 2, Half-Life, Opposing Force,
GLExcess and Return to Castle Wolfenstein in `tools/tecra/`. For Glide, `glide/tests/run.sh`
compares test scenes with reference images (sources from `scripts/fetch-retrogpu.sh`), and
`glide/tests/game.sh` starts any game with a freshly built library.

## Analysing the original driver (local only)

1. Verify `vendor/t820vid8.exe` with `shasum -a 256 vendor/t820vid8.exe`.
   The expected SHA-256 is `5fccacbe3d2da8c791a7b5d9e9ce612e5451a244a9566b8855eefd75b56bda3c`.
2. `scripts/setup-ghidra.sh` (Java 21, about 570 MB download). Skip it if you already have
   Ghidra 12.x: set `GHIDRA_HOME` to its directory (the one containing
   `support/analyzeHeadless`), e.g. with Homebrew
   `GHIDRA_HOME=/opt/homebrew/opt/ghidra/libexec`.
3. `scripts/unpack.sh`
4. `scripts/analyze.sh` → results in `work/out/` (local only): the HAL, the 16-bit driver and
   four VxDs (flattened into `work/flat/`). The `status` column in `*.functions.tsv`: `ok`
   (full decompilation), `partial`, `failed`, `import`.

## Rules

- The original driver is decompiled for interoperability only (Polish Copyright Act,
  art. 75(2)(3)). No Trident code is copied: registers and behaviour are described in our own
  words and the driver is written from scratch.
- Memory and chip clocks (MCLK, engine clock, SDRAM timings) are never changed.

## License

The project's MIT license excludes the original Toshiba package in `vendor/t820vid8.exe`.

Own code: MIT (`LICENSE`). The OpenGL core is Mesa 7.8.2 (MIT, © Brian Paul and others),
downloaded separately; the patches in `gl/mesa-patches/` are under Mesa's license. Parts of the
Glide libraries come from RetroGPU (MIT, © The Nulph, `glide/LICENSE.RetroGPU`). Trident,
CyberBlade, Toshiba, Tecra, 3dfx, Voodoo and Glide are trademarks of their respective owners; this
project is not affiliated with them.
