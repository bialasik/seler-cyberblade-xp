# Seler Driver for Trident CyberBlade XP

A faster Windows 98 graphics driver for the Trident CyberBlade XP (PCI 1023:9910) in the
Toshiba Tecra 8200, written from scratch. It adds hardware OpenGL, which the original
Trident/Toshiba driver lacks, and speeds up DirectDraw/Direct3D. The project documentation
in `docs/` is in Polish.

- **`gl/` – `TRIDGL.DLL`**: hardware OpenGL driver (ICD) built on the Mesa 7.8.2 core. The
  original Toshiba package only has Microsoft's software OpenGL. Quake 3 Demo `demo001`,
  16 bpp, full screen: 61.6 fps at 640×480 and 29.7 fps at 1024×768 (about Riva TNT2 M64
  level, `docs/28`).
- **`hal/` – `TRID9910.DLL`**: DirectDraw/Direct3D HAL proxy. It loads the original HAL
  (`TRI9910O.DLL`) and, in `new` mode, takes over part of the callbacks (Blt, Lock, Flip,
  status; `docs/06`). It also gives the ICD access to the chip (`hal/tridicd.h`).
- **`cfg/` – `TRIDCFG.DLL`**: "3D Driver" tab in Display Properties (Advanced) with the ICD
  and HAL settings (`docs/29`).
- **`tools/`**: test bench (agent on the Tecra, `tecractl.py`), benchmark programs, game
  benchmark scripts, analysis tools.
- **`docs/`** and [CLAUDE.md](CLAUDE.md): hardware documentation, analysis of the original
  driver (for interoperability only), plans and measurements. Start with
  `docs/10-przekazanie.md`.

## Requirements

- Toshiba Tecra 8200 (Trident CyberBlade XP, revision 0x63), Windows 98 SE.
- The Toshiba display driver 6.50.6046 (`TRID22.INF`). The original
  [Toshiba package](vendor/t820vid8.exe) provides the `.drv`, VxDs and original HAL.
  Release ZIPs include this package starting with `v0.1.2-rc.2`.
- A CPU with SSE (Pentium III) for Mesa's SSE paths.

## Building (macOS/Linux)

MinGW-w64 i686: `brew install mingw-w64` (or the `gcc-mingw-w64-i686` package on Linux),
Python 3, GNU make. The scripts need bash (Linux, macOS, WSL on Windows).

- HAL: `cd hal && make` → `hal/build/trid9910.dll`, checked for Win98 compatibility by
  `tools/pe9x.py`. Details: [docs/04-budowanie-win98.md](docs/04-budowanie-win98.md).
- ICD: `scripts/fetch-mesa.sh` (Mesa 7.8.2 sources into `work/ext/`), then `cd gl && make` →
  `gl/build/tridgl.dll`, checked by `tools/pe9x.py check-icd`. Results:
  [docs/07-opengl.md](docs/07-opengl.md),
  [16 bpp performance and Quake 3 profiling](docs/09-wydajnosc-opengl-16bpp.md).
- Tab: `cd cfg && make` → `cfg/build/tridcfg.dll`.

## Release packages

Download the driver ZIP and its SHA-256 checksum from [Releases](https://github.com/bialasik/seler-cyberblade-xp/releases).
Extract the entire ZIP and run `SETUP.EXE`. Keep `T820VID8.EXE` beside it so setup can
install the original driver if needed. Keep the extracted folder until installation finishes.

Pushing a version tag such as `v1.2.3` triggers GitHub Actions. It builds the HAL, ICD,
settings tab and installer from that tag, checks the Win98 binaries, then publishes
the ZIP and checksum. Tags such as `v1.2.3-rc.1` create prereleases.
For a local package, build the three DLLs as above, run `make -C setup`, then
`bash scripts/package.sh v1.2.3`. Output goes to `dist/`.

## Manual installation on Windows 98

1. In `C:\WINDOWS\SYSTEM`, rename the original `TRID9910.DLL` to `TRI9910O.DLL` and copy
   `TRID9910.DLL`, `TRIDGL.DLL` and `TRIDCFG.DLL` from this project there.
2. Create `C:\TRIDTEST\HAL.INI` with the lines `[hal]` and `mode=new` (without this file
   the proxy behaves like the original, `mode=orig`).
3. Register the ICD: `regedit /s gl\tridgl.reg`. `gl\untridgl.reg` removes the entry and
   restores Microsoft's software OpenGL.
4. Tab: `regedit /s cfg\tridcfg.reg` (uses the `Display\0001` key, as on the Tecra 8200;
   `cfg\untridcfg.reg` removes it).
5. ICD settings go in `C:\TRIDTEST\TRIDGL.INI` (`[gl]` section, see `docs/29`). Restart
   Windows.

To go back to the original driver: restore `TRI9910O.DLL` as `TRID9910.DLL` and remove the
ICD entry.

## Test bench (Tecra on the local network)

Agent: `cd tools/tecra/agent && make` → `build/tagent.exe`; test programs:
`cd tools/tecra/bench && make` → `build/ddtest.exe`, `build/d3dbench.exe`,
`build/engtest.exe`, `build/fliptest.exe`, `build/glbench.exe` and others. Control from the
Mac: `python3 -I tools/tecra/tecractl.py --help` (first `init --mac-ip …`, then
`serve-agent`). Description: [docs/05-testy-na-tecrze.md](docs/05-testy-na-tecrze.md).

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
downloaded separately; the patches in `gl/mesa-patches/` are under Mesa's license. Trident,
CyberBlade, Toshiba and Tecra are trademarks of their respective owners; this project is not
affiliated with them.
