# Plan: a better driver for Windows 98

Dec 11, 2026 · @marcin

A driver better than Trident's can be built in stages: first measure and observe the existing driver, then build a custom 32-bit DirectDraw/Direct3D HAL, and finally replace the entire stack if needed. Keep display modes, the LCD panel, and TV-out on Toshiba's code as long as possible, since these are the most device-specific and least rewarding parts to replace.

## How the Windows 98 graphics driver is built

The Win98 graphics driver consists of four separate modules, loaded by different parts of the system. Each can be replaced independently, so Trident's driver can be swapped out piece by piece.

&#91;embedded content: Windows 98 graphics driver layers · 4 Trident modules\]

The highlighted HAL is the target of stages 1 and 3: DirectDraw loads it by name, so it can be replaced without changing `trid9910.drv` or the mini-VDD.

| Module | Runs where | What it does | Trident's module |
| --- | --- | --- | --- |
| Display mini-driver (`.drv`) | 16-bit, ring 3, with I/O port access | sets modes and handles GDI; passes anything it does not accelerate to the DIB engine (`DIBENG.DLL`) | `trid9910.drv` |
| Mini-VDD (`.vxd`) | 32-bit, ring 0 | virtualizes the card for DOS windows, mode switching, kernel services | `tvdd9910.vxd` (plus `tguimm.vxd`, `thotkey.vxd`) |
| DirectDraw/Direct3D HAL (`.dll`) | 32-bit, ring 3 | blits, surfaces, overlay; Direct3D through `D3dDrawPrimitives2` | `trid9910.dll` |
| OpenGL ICD (`.dll`) | 32-bit, ring 3 | all OpenGL; the display driver only supplies the library name | not in the Win98 package (`tridicdf.dll` is only in the 2000/XP packages) |

Mechanisms relevant to the plan:

- **Loading the HAL.** DirectDraw receives a `DD32BITDRIVERDATA` structure from the 16-bit driver with the 32-bit DLL name, entry-point name, and context (`ddrawi.h`). This lets you substitute your own DLL without touching the `.drv`.
- **Direct3D in the DX7 model.** The HAL responds to `GetDriverInfo` for `GUID_D3DCallbacks3` with a `D3DHAL_CALLBACKS3` structure. Its main work is done by `DrawPrimitives2` ([Microsoft documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_callbacks3)). In Win98, the query structure is named `DDHAL_GETDRIVERINFODATA`.
- **OpenGL.** The display driver only needs to handle one escape function (0x1101), which returns the ICD library name ([vmdisp9x](https://github.com/jhrobotics/vmdisp9x)). The rest of OpenGL is an ordinary ring 3 DLL.
- **DIB engine.** The mini-driver must set modes and handle housekeeping, but can delegate all drawing to the DIB engine and accelerate selected operations only ([OS/2 Museum](https://www.os2museum.com/wp/windows-9x-video-minidriver-hd/)).

## Work stages

Each stage ends with something that works and can be measured. Only the stage 1 data will tell whether Trident wastes time in CPU-side driver work or the hardware is simply slow.

1. **Stage 0: setup and baseline measurements (1–2 weeks).**
   - Clean Windows 98 SE install on the Tecra, Toshiba driver `t820vid8.exe`, debugger over serial cable.
   - Done when you have repeatable 3DMark99/2000 results, a Quake III timedemo (OpenGL), one Direct3D game, and a saved DXCapsViewer dump.
2. **Stage 1: HAL proxy, for observation.**
   - A DLL named `trid9910.dll` with the expected entry point, which loads the original under a different name and wraps its DirectDraw callbacks and `D3DHAL_CALLBACKS3`.
   - Measures each call's duration (RDTSC) and records the `DrawPrimitives2` command stream.
   - Done when you know how much frame time the driver spends on the CPU, how much is spent waiting for the chip, and which commands or state changes cost the most.
   - Bonus: you can already improve reported capabilities or combine small calls.
3. **Stage 2: reverse engineering and a register database.**
   - Analyze `trid9910.dll` in Ghidra: find the MMIO pointer and write functions, then map DP2 commands to register sequences.
   - DOS register testbed: map BAR1 and experiment on live hardware, starting with known 2D registers from the dossier, then 3D.
   - Store results in a machine-readable file (offset, bits, meaning, source), so they can later be used under Linux too.
   - Done when you can draw a textured triangle with a Z buffer from DOS without Windows.
4. **Stage 3: custom HAL instead of `trid9910.dll`.**
   - Keep Toshiba's 16-bit driver and mini-VDD, so modes, panel, and TV continue to work as before.
   - Start with DirectDraw: blit, fill, color key, flip, overlay. Then Direct3D DX7: `DrawPrimitives2` with primitive batching and minimal waiting for the chip.
   - Code structure reference: vmhal9x (MIT license).
   - Done when dxdiag passes DirectDraw and Direct3D tests and the stage 0 benchmarks improve.
5. **Stage 4 (optional): full stack.**
   - Custom `.drv` based on vmdisp9x/boxv9x (MIT, Open Watcom 1.9), with 2D acceleration through the XP engine, custom mini-VDD, and custom ICD.
   - Makes sense only if stage 3 hits a private `.drv`↔`.dll` interface barrier or GDI 2D proves to be a bottleneck.

The most likely sources of gains, to be confirmed in stage 1: fewer waits for the chip, primitive batching, state caching, more efficient texture uploads (AGP or DMA, if the chip supports them).

## Quick wins without writing a driver

These steps cost nothing and immediately show whether the weak link is Trident's driver or the hardware.

- **SciTech GLDirect 5:** OpenGL implemented through the Direct3D driver, for Windows 95–XP. SciTech released the source in 2007, and the SourceForge project is MIT-licensed ([SourceForge](https://sourceforge.net/projects/gldirect/), [GitHub fork](https://github.com/MrRendroc/gldirect)). Toshiba does not provide an ICD for Windows 98, so GLDirect is the only route to accelerated OpenGL there. A wrapper over your own HAL is the fastest way to OpenGL and also shows how much the HAL alone helps.
- **Drivers:** the latest Toshiba Win98 driver and Intel AGP driver for the 815EM.
- **Game settings:** 16 bpp, native panel resolution or 640×480 without scaling (`TSETUP.EXE`).

On the VOGONS forum, a user called GLDirect “amazing” for their Trident laptop (model unknown) ([thread](https://www.vogons.org/viewtopic.php?p=110214)). This is an anecdote, not a measurement, so compare it yourself.

## Workstation and tools

Everything except the laptop itself can run on a modern computer. The Tecra is needed for testing, debugging, and measurements.

| Purpose | Tool | Notes |
| --- | --- | --- |
| Compile `.drv`, `.vxd`, `.dll` | Open Watcom C/C++ 1.9 | used to build [boxv9x](https://www.os2museum.com/wp/windows-9x-video-minidriver-source-code/) and vmdisp9x (`wmake`) |
| DirectDraw and Direct3D headers | `ddrawi.h`, `d3dhal.h` from the DirectX DDK or equivalents from ReactOS and Wine | `DDHALINFO`, `DD32BITDRIVERDATA`, `D3DHAL_CALLBACKS3` |
| Kernel debugging | WDEB386 from the Win98/Me DDK or SoftICE, null-modem cable to another computer | Tecra has a 16550-compatible serial port |
| Analyze `.dll` and `.drv` | Ghidra (built-in PE and NE loaders) | `trid9910.dll`, `trid9910.drv` |
| Analyze `.vxd` (LE format) | [ghidra-lx-loader](https://github.com/oshogbo/ghidra-lx-loader), [le\_disasm](https://github.com/mefistotelis/le_disasm), or Binary Ninja with vxdninja | the LX loader is reported to have relocation issues for VxDs |
| Register testbed | DOS + DJGPP, physical memory mapping through DPMI | experiments without restarting Windows after every hang |
| Measurements | dxdiag, DXCapsViewer, 3DMark99/2000, Quake III timedemo | same scenarios before and after each change |

## Risks and decisions

The biggest unknown is the private interface between `trid9910.drv` and `trid9910.dll`. It determines whether a custom HAL is enough or the whole stack must be replaced.

- **`.drv`↔`.dll` interface.** The custom HAL must take over the context and shared structures passed by the 16-bit driver. Work this out in stage 2 before starting stage 3.
- **Toshiba features.** The LCD panel, TV-out, Fn+F5, and power management are handled by Toshiba code (`tvdd9910.vxd`, `thotkey.vxd`). Replacing the whole stack means reimplementing these or calling the VBIOS.
- **Hangs.** A bad write to the engine can freeze the whole system. Keep a copy of `SYSTEM.INI` and registry keys, verify that Safe Mode works, and use a serial debugger.
- **Law.** Article 75(2)(3) of Poland's Copyright and Related Rights Act permits reproducing code or translating its form without the author's permission when necessary for interoperability of an independently created program. Paragraph 3 prohibits using information obtained this way for other purposes. Do not copy Trident code into your own driver or distribute it. This is not legal advice.

Decisions to make after stage 1:

- Is the goal Direct3D, OpenGL, or both? This determines whether the HAL or ICD/wrapper matters more.
- Do you stay with a HAL on Toshiba's driver or build the full stack?

## First two weeks

- [ ] Clean Windows 98 SE install on the Tecra with Toshiba's driver; record the DirectX version.
- [ ] Null-modem cable and second computer; WDEB386 or SoftICE stops at a breakpoint.
- [ ] Baseline measurements: 3DMark99/2000, Quake III timedemo with GLDirect (the Win98 package has no Trident ICD), one Direct3D game.
- [ ] Save DXCapsViewer dump and dxdiag next to the results.
- [ ] Load copies of `trid9910.drv`, `trid9910.dll`, `tvdd9910.vxd`, `vgartd.vxd` into Ghidra.
- [ ] Find the entry point receiving `DD32BITDRIVERDATA` and MMIO write functions in `trid9910.dll`.
- [ ] Proxy-DLL skeleton that forwards everything and logs calls to a file or serial port.
- [ ] DOS program that maps BAR1 and fills a rectangle using 2D registers from the dossier.

## Sources

- [Windows 95 DDK: display mini-driver components](https://techshelps.github.io/MSDN/WIN95DDK/HTML/S27C2.HTM)
- [OS/2 Museum: Windows 9x Video Minidriver HD+](https://www.os2museum.com/wp/windows-9x-video-minidriver-hd/) and [boxv9x source code](https://www.os2museum.com/wp/windows-9x-video-minidriver-source-code/)
- [vmdisp9x (JHRobotics)](https://github.com/jhrobotics/vmdisp9x), [vmhal9x](https://github.com/JHRobotics/vmhal9x), [SoftGPU](https://github.com/JHRobotics/softgpu)
- [D3DHAL\_CALLBACKS3 (Microsoft)](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_callbacks3) and [DD\_GETDRIVERINFODATA: Win98/Me differences](https://learn.microsoft.com/windows/win32/api/ddrawint/ns-ddrawint-dd_getdriverinfodata)
- [DD32BITDRIVERDATA in ddrawi.h (ReactOS)](https://doxygen.reactos.org/df/d5e/structDD32BITDRIVERDATA.html)
- [GLDirect on SourceForge](https://sourceforge.net/projects/gldirect/) and [VOGONS thread about the source release](https://www.vogons.org/viewtopic.php?p=110214)
- [ghidra-lx-loader](https://github.com/oshogbo/ghidra-lx-loader), [le\_disasm](https://github.com/mefistotelis/le_disasm)
- [Win98/Me debugging: WDEB386 and SoftICE (OSR)](https://community.osr.com/t/how-to-debug-a-windows-me-test-system/2614)
- [Toshiba Tecra 8200: ports (TAIS spec sheet)](https://macdat.net/files/pdf/toshiba/specsheets/tecra_8200.pdf)
- [Copyright and Related Rights Act, art. 75](https://lexlege.pl/ustawa-o-prawie-autorskim-i-prawach-pokrewnych/art-75/)
