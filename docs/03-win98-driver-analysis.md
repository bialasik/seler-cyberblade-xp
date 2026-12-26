# Analysis of the official Windows 98 driver

Dec 11, 2026 · @marcin

## Package and modules

The `t820vid8.exe` installer (2,275,256 B, SHA-256 `5fccacbe…3bda3c`) is a self-extracting WinZip archive containing files compressed in SZDD format. INF `TRID22.INF` installs Trident driver version 6.50.6046-003.22, dated 30 Jan 2001, for `PCI\VEN_1023&DEV_9910&SUBSYS_00011179`.

**The package contains no OpenGL ICD.** The INF neither copies an ICD library nor registers the `OpenGLDrivers` key, and there is no trace of OpenGL in the driver files. OpenGL with this driver under Windows 98 therefore runs only in software (Microsoft's implementation). The Windows 2000/XP packages include `tridicdf.dll`; this one does not. A newer generic Trident driver for Windows 98/Me (6.50.6077-020, 15 Nov 2001; installed on the test Tecra, see `docs/05`) does include the `tridicdf.dll` ICD and registers it in `OpenGLdrivers`. Everything below concerns version 6.50.6046 from Toshiba's package.

| File | Format, size | Role |
| --- | --- | --- |
| `trid9910.drv` | 16-bit NE, 170,368 B | DIB-engine display mini-driver (“DIB Engine based Trident driver”); GDI exports (`BITBLT`, `OUTPUT`, `EXTTEXTOUT`, `STRETCHBLT`, `DIBBLT`…), 2D acceleration through registers 0x2124–0x2184 |
| `trid9910.dll` | 32-bit PE, 415,232 B (MSVC) | DirectDraw and Direct3D HAL (DX7 model), MC/IDCT decoder for DVD; only export is `DriverInit` |
| `tvdd9910.vxd` | LE, 42,377 B | mini-VDD: private API for `.drv` (flag addresses, selectors, AGP buffers), DOS transitions and power management, `DeviceIoControl` 0x8002 (“MiniVDD\_W32\_AGPAlloc”) for HAL AGP buffers |
| `vgartd.vxd` | LE, 25,584 B | Trident's own GART driver, loaded statically; options `DebugGART`, `Force1XRate`, `CommitOverhead` |
| `tguimm.vxd` | LE, 14,501 B | multimedia services (HAL opens `\\.\tguimm.VXD` for DVD) |
| `thotkey.vxd`, `trid_key.dll`, `tridhk32.dll` | LE, NE, PE | Fn keys, display switching, information window |
| `tbdl9910.dll` | NE, 31,696 B | “Video Mode Extension Driver”: BIOS mode extensions (`S_SETVIDEOMODEEXT`, `S_GET_FREE_FRAMEBUF_SIZE`) |
| `tv_tvx.dll`, `dtvs_ch7.dll` | NE | TV encoder drivers (`S_DTV_CONTROL`), the second for a Chrontel chip |
| `tdisplus.dll` and `*ctrl.dll` | PE | display property pages: LCD, CRT, TV, color, MultiView |

The INF enables command lists over AGP and PCI by default (`AGPCmdListOff=0`, `PCICmdListOff=0`), textures in AGP memory (`AGPTexSys=1`), and DVD motion compensation (`MCEnable=1`). Modes: 8/16/32 bpp up to 1400×1050, and 8/16 bpp also at 1600×1200.

## Initialization and `.drv` ↔ `.dll` interface

The HAL has no hardware configuration of its own: it gets everything from a shared data structure in the 16-bit driver. This private interface must be preserved when replacing only the HAL.

`DriverInit(dwContext)` (0xB00B21D0) receives a 16:16 pointer and converts it to a linear address with `MapSLFix`. I refer to this structure as G below.

G is in the `trid9910.drv` data segment (DGROUP:0x652A, 0x127 B); details from the `.drv` side are in the section on the 16-bit driver.

| G field | Meaning |
| --- | --- |
| +0x02 | VDD API entry point (used only by `.drv`) |
| +0x06 | display type (1 or 2 changes D3D configuration) |
| +0x16 | device index; device data is an array of 0x460 B entries at the address in +0x7A |
| +0x20 | linear framebuffer address (surface addresses are offsets from it) |
| +0x4C | linear MMIO address (BAR1); all 0x2xxx registers are relative to it |
| +0x54 | MMIO selector for 16-bit code |
| +0x56, +0x5A, +0x5E, +0x62, +0x66 | configuration flags, including AGP, command lists, reset mode; bit layout from the Windows registry is tabulated with `.drv` settings |
| +0x72 | 16:16 pointer to DirectDraw data (P): `DDHALINFO` (0x1CC B per device) and callback tables |
| +0x88 | “engine busy” byte: 0xFF while working with the chip; set by `.drv` and HAL, and registered by the mini-VDD with VDD as a flag to block display switching (mini-VDD section) |
| +0xD9 | runtime callback `D3dParseUnknownCommand` |
| +0xDD…+0x109 | AGP list block exposed through escape 0x1100/0x69. +0xDD points to the second descriptor, +0xE1 and +0xE9 define the linear range, +0xF1 contains the GPU address ([13](13-architecture-and-performance.md)) |
| +0x10D | base of optional “dual port” area when G+0x5E bit 3 is set, FB + 16 MiB. The bit is clear on the Tecra |

After mapping, `DriverInit` fills the callback tables in P. The 16-bit driver puts them into `DDHALINFO`.

| Structure | Callback | Address |
| --- | --- | --- |
| `DDHAL_DDCALLBACKS` (flags 0xB2) | CreateSurface / CanCreateSurface | 0xB00B2DFE / 0xB00B2BBE |
|  | WaitForVerticalBlank / GetScanLine | 0xB00B35EE / 0xB00B34AE |
| `DDHAL_DDSURFACECALLBACKS` (0xF7B) | DestroySurface / Flip | 0xB00B32DE / 0xB00B3A3E |
|  | Lock / Unlock | 0xB00B405E / 0xB00B424E |
|  | Blt | 0xB00BBD90 |
|  | SetColorKey / GetBltStatus / GetFlipStatus | 0xB00BE48E / 0xB00B3F5E / 0xB00B3FFE |
|  | UpdateOverlay / SetOverlayPosition | 0xB00B7FE0 / 0xB00B7E10 |
| `DDHAL_DDEXEBUFCALLBACKS` (0x1F) | Can/Create/Destroy/Lock/UnlockExecuteBuffer | 0xB00B335E…0xB00B348E |
| `DDHALINFO` | GetDriverInfo | 0xB00B445E |
| `DDHAL_DDMISCELLANEOUS2CALLBACKS` (0x0E) | CreateSurfaceEx / GetDriverState / DestroyDDLocal | 0xB00BE3AE / 0xB00BE36E / 0xB00BE44E |
| `D3DHAL_CALLBACKS` (0x8C) | ContextCreate / ContextDestroy | 0xB00BEDE0 / 0xB00BF5B0 |
| `D3DHAL_CALLBACKS3` (0x0C) | ValidateTextureStageState / DrawPrimitives2 | 0xB00F7400 / 0xB00F2140 |

`GetDriverInfo` handles these GUIDs: Miscellaneous, Miscellaneous2, DDMoreSurfaceCaps, ZPixelFormats, NonLocalVidMemCaps, D3DExtendedCaps, D3DParseUnknownCommandCallback, D3DCallbacks3, VideoPortCallbacks, VideoPortCaps, KernelCallbacks, KernelCaps, and ColorControlCallbacks. For others it returns `DDERR_CURRENTLYNOTAVAIL`.

At startup the HAL opens `\\.\TRID9910.vxd` and calls `DeviceIoControl(0x8002)` with a 0x14 B structure (fields and VxD behavior are in the mini-VDD section). It requests 15 MB for a ring of five 3 MB command-list buffers or, when P+0x543 bit 3 is set, 16 MB: four 2 MB list buffers and a second ring of 4 × 2 MB, probably for vertices on path C. If the VxD allocates less, the HAL takes four buffers of (allocated MB × 64 KB) each. If it allocates nothing or the call fails, the HAL sets G+0x56 bit 18 (`AGPCmdListOff`) and works without command lists (certain). The AGP texture heap is (RAM − buffers − 12 MB)/2, at most 20 MB, unless overridden by the registry value (`AGPTextureSize`).

## Direct3D capabilities reported by the driver

This is a classic DirectX 7 HAL without hardware T&L: the CPU computes all geometry and the chip receives already transformed vertices. However, it reports quite a lot for rasterization, more than the “DX6” catalog descriptions suggest.

| Feature | Value | Source in code |
| --- | --- | --- |
| Interface | DX7 DDI: `DrawPrimitives2` and `ValidateTextureStageState`; no SETTRANSFORM or SETLIGHT | `D3DHAL_CALLBACKS3`, DP2 opcodes |
| T&L | none: `dwMaxActiveLights` = 0, `dwVertexProcessingCaps` = 0 | `D3DHAL_D3DEXTENDEDCAPS` |
| Textures | 1–2048 × 1–2048, repeat and aspect ratios up to 2048 | same |
| Multitexture | `wMaxTextureBlendStages` = 3, `wMaxSimultaneousTextures` = 3 | same |
| Anisotropy | `dwMaxAnisotropy` = 2 | same |
| Guard band | −2048…+2047 (disabled for the SDK “Example” window class) | same |
| Vertices outside the guard band | the chip stalls at x of about 2056 or more (2049 still draws); the original lets them through when a game passes XYZRHW | [45](45-gta3-stalls.md) |
| Stencil, Z, W | 8-bit stencil, W buffer, W fog, Z bias, LOD bias, order-independent antialiasing | `dwRasterCaps` = 0x1673BF |
| Filtering | point, linear, trilinear mipmaps, anisotropic | `dwTextureFilterCaps` = 0x1F03073F |
| Render and Z depth | 16 and 32 bit | `dwDeviceRenderBitDepth` = `dwDeviceZBufferBitDepth` = 0x500 |

**Does the chip have T&L that the driver does not use? (13 Dec 2026, files from `work/tecra/bak6077/`)**
No T&L programming was found in the examined paths for 9910. Comparison with NT, XP Ai1, XP2, and XP4 versions, plus Tecra measurements, is in [docs/12](12-tnl.md).
- Toshiba's 6046 HAL zeros `D3DHAL_D3DEXTENDEDCAPS` and sets neither lights nor vertex processing (certain, from code).
- The newer Trident 6077 HAL has this structure as a constant: `dwVertexProcessingCaps` = 0, `wMaxVertexBlendMatrices` = 0, but `dwMaxActiveLights` = 0xFFFFFFFF and six user clip planes. In both versions `D3DDEVICEDESC_V1.dwDevCaps` = 0x0002BE51 without the `HWTRANSFORMANDLIGHT` bit. During enumeration on the Tecra, the normal HAL and RGB Emulation return the same vertex processing capabilities (0x3F), with no separate TnL HAL.
- Both HALs write the same set of 66 registers in batches (2D, framebuffer start, 3D 0x2C00–0x2DD8, 0x2F10, 0x2F60). There are no registers for matrices, lights, or untransformed vertices; the vertex port and formats from G1 accept only transformed x, y, z, 1/w (certain for these drivers).
- Trident's OpenGL ICD `TRIDICDF.DLL` (6077) has a CPU geometry path (“Generic/MMX,” variable `__GL_FORCE_MMX`), with no sign of geometry on the chip.
- The Blade T64 brochure mentions division of work with the CPU without details. The gate count does not reveal which geometry stages are implemented.

The M1644 brochure claims hardware T&L for the integrated XP core. For discrete 9910 this remains unconfirmed. In Quake 3 at 1024×768, pixel fill is the main bottleneck (58 fps with CPU-only work versus 23 fps with the chip, `docs/09`).

Texture formats (18; for some games the driver deliberately reports fewer):

- RGB: X1R5G5B5, A1R5G5B5, A4R4G4B4, R5G6B5, X8R8G8B8, A8R8G8B8.
- Paletted: P4, P8. Luminance: L8, A8L8.
- Bump mapping: 16-bit DuDv (U8V8), 24-bit and 16-bit DuDv with luminance (U5V5L6).
- Compression: DXT1, DXT2, DXT3, DXT4, DXT5.

Three texture stages with two units per pipeline most likely come from multipass rendering; the connection to the number of stages has not been confirmed. `DrawPrimitives2` repeats the entire primitive set in a loop (function 0xB00C1200) until the state requires another pass.

With antialiasing selected (`D3DRENDERSTATE_ANTIALIAS` = 2), the driver allocates a 1024×960 buffer for a 640-wide surface and renders into it with supersampling (factors about 1.52 and 1.68).

## Rendering paths

`DrawPrimitives2` (0xB00F2140, about 21 KB of code) has three triangle submission paths. Selection depends on the command-list flag (`DAT_b010d0f4`) and the hardware vertex-fetch flag (`DAT_b010d134`).

| Path | How it works | Cost per triangle |
| --- | --- | --- |
| A. Direct MMIO | CPU writes vertex format (0x2818), primitive command (0x281C), and vertex values to port 0x2820–0x2864 | function call per triangle and per vertex, writes to uncached MMIO |
| B. Command list, CPU vertices | same, but encoded in AGP buffer (0xFF80… words plus vertex data) | CPU copies vertices |
| C. Command list, hardware fetch | 0x7FD0–0x7FD5 packet with vertex buffer address, component layout description, and three 16-bit indices | 8-word header per call, then 3 words per list triangle or 2 words per next strip vertex; 12 words per triangle only in “points” and “wireframe” fill modes |

**Status of path C on 9910.** The 7FDx format was reconstructed from HAL code. In [GEOPROBE tests](12-tnl.md), some headers landed in vertex fields. [Original capture from 19 Dec 2026](25-tnl-vertexbufenable-6046.md) confirmed 7FDx emission and corruption of the first frame. Correct fetch from AGP has not been confirmed. The descriptions of path C below cover the driver's intended behavior.

**Path C is disabled by default.** It is enabled by `VertexBufEnable` = 1 in the `tConfig` subkey, and the INF does not set it. Even when enabled, it works only for vertex buffers in video or AGP memory. Vertices in application memory, typical of DX5 and DX6 games, are always copied by the CPU (path B). Without command lists, path A is used.

Features shared by all paths:

- **Culling.** In paths A and B, where the CPU already copies vertices, the driver calculates each triangle's orientation and skips back faces before copying. In path C, the chip performs culling: bit 27 of register 0x2C04 enables it, and bit 16 of the primitive command selects the direction.
- **Vertex reuse.** In path B, the driver compares indices of consecutive list triangles. When a triangle shares an edge with the previous one, it sends only one new vertex, with a code in the command: 0x8000 means three new vertices, while 0x4600, 0x7000, and 0x3800 mean one new vertex at a specified position. The chip therefore has hardware storage for the last three vertices.
- **State in shadow registers.** Render states and texture stage states change only a copy of the registers in the context. Before the first primitive after a change, function 0xB00E1470 (MMIO) or 0xB00E2AA0 (command list) sends the changed register groups 0x2C00–0x2DD8.
- **Multipass rendering.** After drawing the set, the driver asks function 0xB00C1200 whether another pass is needed and then submits the geometry again.
- **Trace buffer writes.** When flag +0x294 is set in the context, each register write also goes to a (register, value) pair buffer. This is a ready-made way to inspect the register stream in a HAL proxy.

## MMIO register map (reconstructed from the HAL)

Addresses are relative to BAR1 (MMIO). Meanings come from how the HAL uses the registers; fields marked “?” are guesses.

**2D engine (used by DirectDraw Blt)**

| Register | Contents |
| --- | --- |
| 0x2120 | status. Bit 2 = 1: no pending display-start change; cleared by a write to 0x216C and set again at the next refresh (certain, `ENGTEST`, `docs/05`). HAL treats this as Flip completion, mini-VDD waits for it after writing 0x216C, and HAL also waits before starting every command list. Bit 7 = 1 while the 2D engine is working (certain, `ENGTEST`); clears about 1 µs before bit 31 of register 0x2800. Bit 5 = 1 when writes are queued in video memory (probable, `ENGTEST` q, 0x2F00–0x2F08 test). Idle value is 0x04 |
| 0x216C | display start: byte offset (4-byte aligned) with bits 25 and 26; Flip writes offset \| 0x06000000, in a D3D context it writes only 0x02000000 and the address to hidden 0x2F10 (certain for code). Mini-VDD writes 0x04000000 before switching to VGA and before sleep, between two waits on 0x2120 bit 2 |
| 0x2110 | mini-VDD writes 0x10000000 before switching to VGA, but only on older chips (not XP) |
| 0x2124 | command word: byte 0 = operation, byte 1 = pixel format code, byte 2 = flags, byte 3 = ROP; write starts the operation. The decoder knows five operations: bits 0–2 = 0 nothing, 2 ROP4 copy (fill), 3 horizontal span, 4 Bresenham line (these three with bit 3 clear), any other value is a copy (certain, `OPPROBE`, `docs/11`). There is no stretch |
| 0x2128 | drawing flags: 4 for copy, 0x4000 for fill, 0x1000 source key, 0x10000 destination key, bits 0–1 for surfaces in AGP (`docs/06`). No direction bits: on overlap the chip chooses direction itself (certain, `ENGTEST`) |
| 0x2130, 0x2134 | source color key (0x2130, enabled by bit 0x1000 in 0x2128) and destination key (0x2134, bit 0x10000). At 16 bpp the value is repeated in both halves, at 8 bpp in all four bytes; HAL uses only the low end of the range (certain, code and `DDTEST` 10–11 in `docs/05`) |
| 0x2138 | destination coordinates X<<16 \| Y |
| 0x213C | source coordinates X<<16 \| Y |
| 0x2140 | size: width<<16 \| height (no subtract-one); 0x2142 is the span length (operation 3) |
| 0x2144 | line pattern (operation 4, from `.drv`) |
| 0x2148, 0x214C | clip rectangle corners X<<16 \| Y (bottom-right inclusive), enabled by bit 30 of 0x2128 (from `BITBLT` in `.drv`, probable) |
| 0x2150 | destination surface: bits 0–20 = offset/16, bits 22–31 = pitch/16 |
| 0x2154 | source surface, same encoding as 0x2150 |
| 0x2158, 0x215C | foreground and background colors |
| 0x2126 | bit 0 set at initialization, bit 1 set by `InternalBusIs128` (from `.drv`) |
| 0x2180–0x21FF | data window: 8×8 pattern and monochrome data, up to 32 words at a time (from `.drv`). On reads the 2D register file is 0x2120–0x215F and the rest of 0x2100–0x21FF mirrors it (`MMIOSCAN`, `docs/11`) |

**Command lists (bus master)**

| Register | Contents |
| --- | --- |
| 0x234C | length: ((bytes/8) − 1) << 13 (i1 datasheet: “X Direction,” number of 8-byte words minus one, bits 31–13) |
| 0x2350 | physical buffer address (i1: system memory address; bit 0 triggers list operation, same as 0x2368 bit 19) |
| 0x2354 | cleared before start |
| 0x2368 | start: 0xA0000 (local/PCI memory) or 0xA0001 (AGP). According to i1 datasheet: bit 19 = channel 1 read (list), bit 17 = channel 1 destination is engine command queue, bit 16 = channel 1 enabled, bit 18 = channel 1 interrupt, bit 0 = channel 0 (textures from AGP); HAL therefore writes bits 19 and 17, and also 0 for AGP (probable for XP) |
| 0x236C | 0x10000000 before start (counter reset?) |
| 0x2370 | status; bit 8 = transfer in progress (i1: channel 1 busy; bit 9 = channel 1 interrupt, bits 0 and 1 channel 0, bits 16 and 17 channel 2) |

The 0x2300 register layout matches the bus master description in the CyberBlade i1 (VT8601A) datasheet.

**3D engine: control and vertices**

| Register | Contents |
| --- | --- |
| 0x2800 | engine status. Bit 31 = 1: 2D engine idle, clears during 2D operations along with bit 9 (certain, `ENGTEST`); bit 0 = 3D or list idle (unchanged during 2D operations). `.drv` considers the whole chip idle when 0x2800 & 0xC1FF77FF = 0x80AA02FF; idle value is 0x84AA8AFF. During 3D work the value changes all the time, during pure 2D operations only for a few µs at the end of each one; on a stopped chip it stands still, except for bits 0, 1 and 17, which flicker when the 2D engine is the one that stopped. While the screen mode changes, it reads as all ones for about 0.2 s (certain, [07](07-opengl.md)) |
| 0x2804 | `.drv` writes constant 0x19980824 when setting a mode (meaning unknown) |
| 0x2818 | vertex format: bits 8–15 = components (0x8000 z, 0x4000 rhw, 0x2000 color, 0x1000 specular, 0x0C00 texture 0, 0x0300 texture 1), low byte = primitive type (`docs/08`) |
| 0x281C | primitive command; pattern 0x1FFF00 in bits 8–20 causes a hang |
| 0x2820–0x2864 | vertex data port (up to 18 words) |

**3D engine: render state (written from shadow registers)**

| Register | Contents |
| --- | --- |
| 0x2C00 | bit 8 = stencil, bit 12 = Z bias |
| 0x2C04 | enables: bit 0 dithering, 1 alpha blend, 2 fog, 3 specular, 5 color key, 8 perspective, 11 line pattern, 12 stipple, 15 alpha test, 19 Z write, 20 Z test, 22 video memory write queue (0x2F00–0x2F08), 27 culling? D3D state writes the whole register, so it also clears bit 22 |
| 0x2C08–0x2C14 | fog mode, fog color, fog start, 1/(end − start) (`docs/08`) |
| 0x2C1C, 0x2C20 | Z bias |
| 0x2C24, 0x2C28 | Z buffer: address and pitch |
| 0x2C30, 0x2C38 | zero in D3D state; blend factors are in 0x2C3C (`docs/08`) |
| 0x2C34 | bits 16–23 = alpha reference value, bits 29–31 = alpha test function |
| 0x2C50, 0x2C54 | render target: address, pitch; bits 24–27 of 0x2C54 = ROP2 |
| 0x2C60–0x2C70 | stencil: write mask, mask, reference value, operations, and function (bits 25–27) |
| 0x2C80, 0x2C84 | target size and clip rectangle |
| 0x2C8C | line pattern |
| 0x2C94 | color write mask (plane mask) |
| 0x2CBC, 0x2CC0 | table select (0x20000 = fog table) and table data port, 64 words |
| 0x2D00–0x2DD8 | texture units, mipmap level slots, and combiners: see `docs/08` (G1 stage) |
| 0x2D28 | texture border color |

**Hidden registers**

| Register | Contents |
| --- | --- |
| 0x2FFC | unlock key; before every write to 0x2F40–0x2F50 the HAL writes 0x46455858 and 0x41584998 in sequence |
| 0x2F40–0x2F50 | 3D engine parameters restored after reset (constant values) |
| 0x2F70, 0x2F74 | `.drv` writes the same two key values here as the HAL writes to 0x2FFC, once before a series of writes |
| 0x2F00–0x2F08 | register write queue in video memory, 256 KB: 0x2F00 = address/16 (reads return 0), 0x2F04 = size/16 − 1, 0x2F08 = 0x882000 (0x2000 is probably size/32; remainder unknown); enabled by bit 22 of 0x2C04. While the engine is working or the queue is nonempty, register writes go into the ring and the chip executes them in order; the CPU does not wait. Corresponds to “Command List Control Unit” in the CyberBlade i1 datasheet (registers 0x23B0/0x23B4 there). Tested with `ENGTEST` q: four operations written in 2.2 µs, 50 copies in 29 µs, all pixels correct (certain that non-waiting writes work through the queue; no test without the queue) |
| GR2A bit 0 | `.drv` clears it while polling status and permanently after HAL load; meaning unknown. The video memory queue works with it both clear and set, and status can be read in both states (`ENGTEST` q, certain) |

Full “shadow register offset → register” pairs are in workspace script `re/tools/regmap.py`. This document does not publish Trident code or disassemblies, only conclusions about hardware registers.

## Command list packet format

A command list is a sequence of 32-bit words in an AGP buffer (or local memory). The chip reads it as bus master. The word types below are confirmed by a list capture from a `D3DBENCH` run (`docs/05`, “3D diagnosis”): every word maps to these packets, with none unknown.

| Word | Meaning | Confidence |
| --- | --- | --- |
| `0x7F88 iii M` | register write: `iii` = (register − 0x2000)/4, `M` = byte mask (0xF = full word); next word is the value | high |
| `0x7F9x …`, `0x7FAx …` | write 2 or 3 registers with one header, (bits 20–21) + 1 data words: bits 10–19 = first register index, bits 0–4 (and 5–9 for three) = low bits of later indices in the same 32-register block (`docs/08`); e.g. Z buffer (address and pitch), render target, clip rectangle | high |
| `0x7FB0 \| n << 10 \| iii` | sequence: n consecutive words starting at register 0x2000 + 4·iii (e.g. texture address 0x2D50) | high |
| `0xFF80 0000` | NOP, padding to 16 bytes at end of buffer | high |
| `0xFF80 0000 \| v`, v with bit 0 set | triangle command (like write to 0x281C), followed by vertex data; bit 0x8000 = three new vertices, bit 0x4000 = one new (strip, fan, second quad triangle) | high |
| `0xFF80 0000 \| v`, v with bit 0 clear | vertex format (like write to 0x2818); low byte is primitive type | high |
| `0x7FD0 …` through `0x7FD5 …` | hardware vertex fetch: header with format, two halves of vertex buffer address, two component layout words (4 bits per component), extra parameter | medium |
| `0x7FD04210` | terminator for vertex fetch packet | medium |

**Vertex format** (from command list capture, confirmed after G1, `docs/08`): a vertex has x and y words, then one word for each set bit 8–15 in the format: 0x8000 z, 0x4000 rhw, 0x2000 color, 0x1000 specular, 0x0C00 texture 0 coordinates (u, v), 0x0300 texture 1. An untextured triangle with z, rhw, and color is 1 + 3 × 5 = 16 words; with a texture, 22 words.

**How the original encodes common operations** (from list capture, certain for `D3DBENCH`):

- Triangle list: command and three full vertices for each triangle.
- Indexed quad (two triangles sharing an edge): second triangle as a command with one vertex.
- Strip: after the first triangle, command with one vertex for each next one (6 words instead of 16).
- Color and Z clear: two fills using 2D engine, each with three 1×1 blits (bug workaround, see “Synchronization” below).
- Texture change: about 15 state register writes (0x2C00, 0x2C04, 0x2D00, 0x2D04, 0x2D0C, 0x2D10, 0x2D30, 0x2D38, 0x2D80, 0x2D94, 0x2D98, 0x2DB0, 0x2DC8, 0x2DD4, 0x2DD8), a sequence with texture address to 0x2D50, and new vertex format; when switching between two textures of the same format, only the address changes.

**Packet cost** (measured with `LISTTEST`, `docs/05`): chip fetches the list at 23 ns per word (about 174 MB/s from AGP); a register write costs as much as its two words (46 ns), including 3D registers; starting a list adds about 7 µs.

A packet on the hardware vertex-fetch path (with solid fill) covers an entire call for one primitive type:

1. `0x7FD0` header with vertex format.
2. `0x7FD1` and `0x7FD2` with low and high halves of vertex buffer address.
3. `0x7FD3` and `0x7FD4` with vertex component layout (4 bits per component).
4. `0x7FD5` with extra parameter.
5. Two `0xFF80…` words: primitive command and vertex format.
6. Vertex indices, each in a separate 32-bit word. List: three words per triangle. Strip: first three indices, then a pair (`0xFF80…` command word, index) per following vertex; command alternates bits 0x4600 and 0x7000.
7. `0x7FD04210` terminator.

An indexed triangle list therefore costs 3 words per triangle plus 9 words per call. This is a reasonable format. The version with the header repeated per triangle (12 words) occurs only in “points” and “wireframe” fill modes. Indices occupy full words although they are 16-bit; whether the chip accepts two packed per word needs checking on hardware.

When closing a buffer, the HAL pads it with NOP words to a multiple of 16 bytes, marks it pending, and switches to the next. If the engine is not busy (0x2370 bit 8 = 0), it starts the transfer immediately.

## Synchronization, reset, and chip bug workarounds

**Waiting.** Function 0xB00BE9D9 first waits for command list transfer to finish (0x2370 bit 8), then for 3D engine idle (0x2800 bit 0). Limits are 100,000 and 5,000,000 MMIO reads. Each PCI read takes many CPU cycles, so the second limit is on the order of many seconds.

**Hang detection.** The driver considers the engine hung when a limit is exceeded or bits 8–20 of register 0x281C match pattern 0x1FFF00. It then resets:

1. Toggles CR3A (0x34, then 0x30) and CR36 (0x98).
2. Unlocks the hidden registers five times using the key in 0x2FFC and writes constants to 0x2F40–0x2F50.
3. Sets flags in 0x2126, recreates command lists, and marks all 3D state for resubmission.
4. Waits for 0x2800 to show bits 31 and 0.

The sequence works: `glide/hang.c` used it to recover the chip in the middle of a game without restarting Windows (certain, 2026-12-23, [43](43-glide-plan.md)). Byte 0x2126 must be written back after the reset.

**Blt workaround.** After each fill, and after a copy only when a Direct3D context exists, the HAL repeats the command twice at 1×1 pixel size. Probable reason: the chip holds the first triangle after a 2D operation until the 2D engine has nothing left in its queue, but it does not hold the register writes that follow that triangle (certain, measured 23 Dec 2026). The triangle is then drawn with the state of the next ones, and the chip can stop. The 1×1 blits only delay the list and are not enough after several 2D operations. The reliable way is a triangle outside the clip window before and after a group of 2D operations, with the state of its neighbours; inside a list the 1×1 blits are then unnecessary ([43](43-glide-plan.md), "Chip hangs and their cause").

**Blt and command lists.** Correction to earlier description (“Blt drains the pipeline and programs the engine through MMIO”): in list mode, Blt writes 2D engine registers to the current buffer as write packets (certain). Without a D3D context and with a windowed context, it closes the buffer after each blit and starts the next only when the chip is idle, so at most one blit is in flight and CPU waits for the previous one. It drains the whole pipeline before a blit only with a windowed context (without color key) and for copies from system memory. Register encoding details: `docs/06`.

**`EnableAGPAdjust` registers.** When this value is present in the Windows registry, HAL sets SR11 = 0x92, GR A2 = 0x13, and toggles GR A1 between 0x93 and 0x13. The meaning of these bits is unknown; this is probably AGP interface tuning.

## Registry settings and game exceptions

Both modules have many switches. Some are useful for measurement before writing new code: they let you disable individual paths in the original driver.

**HAL (`trid9910.dll`)** reads settings from three places: `tConfig` subkey under the driver key (same location populated by INF), `HKLM\SOFTWARE\Trident Microsystems\D3DPerformance`, and `BladeXP.dat` INI file in the Windows system directory.

| Value | Location | Action (from code) |
| --- | --- | --- |
| `VertexBufEnable` | `tConfig` | enables hardware vertex fetch; **disabled by default**, only value 1 enables it, and INF does not set it |
| `AGP2XMode`, `AGPTexSys`, `MCEnable` | `tConfig` | AGP 2× mode, textures in AGP, DVD motion compensation; enabled by default, value 0 disables |
| `AGPCmdBufSize`, `AGPTextureSize` | `tConfig` | command list buffer and AGP texture heap sizes |
| `TextureFormatCnt` | `tConfig` | number of texture formats to report: lower of registry and default (18), minimum 10; INF sets 20, so result is 18 |
| `EnableAGPAdjust` | `D3DPerformance` | tune SR11, GR A1, GR A2 registers |
| `ForceAGPTexture` | `D3DPerformance` | forces textures into AGP |
| `ZDualPort`, `TDualPort` | `D3DPerformance` | checked only with one G config flag; refer to area 16 MB after framebuffer start; meaning unclear |
| `OperationFlags`, `TextureFormatCnt`, `ViewPortAdjust` | `BladeXP.dat` | per-program profile: INI section is program file path; file is not in package |

**2D driver (`trid9910.drv`)** reads `tConfig` at startup. Most values are single bits in G flag words, described in the table (name, word, mask, default). Text value “1” sets a bit that is clear by default; in the other group, “0” clears a bit set by default. Other values or missing entries leave the default (certain). HAL also reads these bits, so some switches affect Direct3D.

| Value | G bit | Default | INF | Purpose (from code) |
| --- | --- | --- | --- | --- |
| `NotBiosDefRef` | +0x56 bit 12 | 0 | – | |
| `MonitorDeviceSwitching` | +0x62 bit 5 | 0 | – | |
| `PCIRetryOff` | +0x62 bit 19 | 0 | 0 | |
| `OffScreenDeviceBitmap` | +0x62 bit 10 | 0 | 1 | GDI bitmaps in video memory |
| `AGPCmdListOff` | +0x56 bit 18 | 0 | 0 | HAL does not use command lists |
| `2DAGPCmdListOn` | +0x5A bit 15 | 0 | – | 2D command list (below) |
| `PCICmdListOff` | +0x56 bit 17 | 0 | 0 | disables 256 KB area from 0x2F00–0x2F08 registers (below) |
| `AGPTextureOff`, `AGPTextureOnly`, `ForceAGP1X` | +0x5A bits 1, 2, 3 | 0 | – | |
| `ForceDVDAGP1X` | +0x56 bit 8 | 0 | – | |
| `AGPFlagEffect` | +0x5A bit 5 | 0 | – | |
| `TVBypassIsOff` | +0x5A bit 18 | 0 | – | |
| `DrvSupportSubtitle`, `InternalBusIs128`, `MonitorHas2State` | +0x5E bits 0, 2, 5 | 0 | – | `InternalBusIs128` sets bit 1 of register 0x2126 |
| `PowerSavingOn` | +0x5E bit 11 | 0 | – | |
| `EnableDualPort`, `EnableMemPatch`, `EnableS2MPatch` | +0x5E bits 3, 7, 10 | 1 | – | |
| `CubemapTexture`, `HSCBOff`, `EnableAGPDrvDefault` | +0x5E bits 12, 13, 14 | 1 | – | |

Not in table: `GraphicEngineDisable` = 1 sets a flag on both devices that routes all GDI to DIB engine (useful measurement switch); screen rotation and TV settings are read separately.

**Per-program settings (ContextCreate, 0xB00BEDE0).** When creating a context, HAL gets the window class using `GetForegroundWindow` and searches a table at 0xB010D13C (16 B per entry: name, context behavior flags +0x2A4, value for +0x624, setting bytes), then `BladeXP.dat` in system directory (section = window class, `GetPrivateProfileInt`: `OperationFlags` overrides flags, `TextureFormatCnt`, `ViewPortAdjust`). Meaning of +0x2A4 flag bits from code: bit 0 = Lock returns immediately without waiting on chip (when command list active and context full-screen); bit 1 = do not wait for 0x2120 bit 2 before submitting list; bit 2 = change in Blt and texture blit; bit 4 = different viewport constant (certain as to code sites, effects probable). Benchmark `BenD3DIM` (probably 3D WinBench) gets flags 5, so unsynchronized Lock, plus bit 1; window `Afx:400000:3` gets bit 2. In one condition ContextCreate clears bits 0, 1, and 4 for a 640-wide render target (probable); `OperationFlags` = 1 or 2 profile for `D3DBENCH` at 640×480 did not change results (`docs/05`).

**Game exceptions.** HAL recognizes applications by window class, title, or file name and changes behavior, usually number of texture formats reported or viewport settings:

- NHL 2000, Deus Ex (Unreal engine window class), Metal Gear Solid PC, a game by The Creative Assembly;
- Need for Speed High Stakes and NFS3, Looking Glass window shell games (probably Dark: Thief engine, System Shock 2), Battlezone 2;
- Baseball 2000, Triple Play 2001, FIFA 2000, LithTech engine games;
- files `TW2001.EXE`, `GAME.RUN`, `GAME2.RUN`;
- benchmarks: BenD3DIM, ZDBench32Frame, “DirectDraw Test Application,” SDK examples (“Example” class).

HAL also reads `\BladeXP.dat` from the system directory. It is an INI-format game profile database described above; the driver does not install it.

This is probably a list of games with known driver bugs. It is worth using as a compatibility test suite for a new driver.

## 16-bit driver `trid9910.drv`

Findings from full decompilation (555 functions). Addresses follow Ghidra: code segments 1000–1040, data (DGROUP) 1048. Confidence: “certain” means directly visible in code; “probable” is interpretation; “to check” requires the Tecra or another module.

### Structure

- Mini-driver based on Microsoft's DIB engine. Each GDI export either programs the chip or delegates work to the DIB engine function with the same meaning. Simple exports (`COLORINFO`, `PIXEL`, `SCANLR`, etc.) jump straight to DIB engine (certain).
- `BITBLT` and `EXTTEXTOUT` jump through two pointers in DGROUP (0x2D90 and 0x2D98). By default they point to MMIO register-writing versions (1028:0110, 1000:8100). When 2D command list is active, driver replaces them with list versions (1030:0110, 1000:99A0). `OUTPUT`, `DIBTODEVICE`, and `STRETCHDIBITS` contain both versions and select using G+0x56 bit 19 (certain).
- Segment 1020 handles software screen rotation (90°, 180°, 270°) through a shadow buffer (probable).
- Imports only KERNEL, DIBENG, and WIN87EM. Talks to mini-VDD through VDD API and HAL through G structure (certain).

### G structure and driver state

G is a block in `.drv` data segment at DGROUP:0x652A, length 0x127 B, zeroed at startup. Driver obtains VDD API entry point (+0x02) immediately after through INT 2Fh, AX=1684h, BX=000Ah (certain). Shared fields with HAL are described in initialization section.

Driver state is held in flag words, selected meanings (certain from code, names are mine):

| Bit | Meaning |
| --- | --- |
| +0x56 bit 0 | Windows in background (full-screen DOS): do not touch chip |
| +0x56 bit 10 | DOS owns the VGA memory (also set briefly before bit 0): the HAL's `DrawPrimitives2` and `Blt` return success without drawing, Lock returns `DDERR_WASSTILLDRAWING` |
| +0x56 bit 2 | INT 10h and INT 2Fh hooks installed |
| +0x56 bit 19 | 2D command list ready and in use |
| +0x5A bit 6 | D3D context with the write queue (set by the HAL's ContextCreate, cleared by ContextDestroy when the context table is empty); while set, a `.drv` mode set clears SR99 bit 0 and the gamma ramp has no effect in hi-color (docs/09) |
| +0x5A bit 9 | 256 KB area from 0x2F00–0x2F08 registers enabled |
| +0x5A bit 27 | DirectDraw active (driver object exists) |
| +0x5A bit 28 | LithTech game (HAL, by window class; cleared together with bit 6) |
| +0x62 bit 4 | Windows 98 or later (version ≥ 4.10 from `GetVersionEx`) |
| +0x62 bit 11 | DirectDraw has created driver object (counter in P) |
| +0x62 bit 15 | system build number ≥ 0x403; Windows 98 qualifies. This bit controls whether wait functions check command list transfer |

### Interaction with DirectDraw and HAL

The driver handles DCI commands through which Windows 98 DirectDraw talks to display driver (escape in `CONTROL`, function 1008:A5F6; certain):

- `DDGET32BITDRIVERNAME` returns name `TRID9910.DLL`, entry point `DriverInit`, and 16:16 pointer to G as context. Immediately afterward `.drv` saves GR2A and clears bit 0.
- `DDCREATEDRIVEROBJECT` builds `DDHALINFO` (1008:DC4E) and returns its address. Conditional 16 MiB heap from G+0x10D (1008:DFA8–E055) and AGP heap of size from P+0x547 (1008:E093–E0D5) have separate activation conditions.
- `DestroyDriver` is a 16-bit `.drv` callback (1008:DB62) entered in `DDHAL_DDCALLBACKS`.

**Entering DirectDraw mode.** Creating driver object (1008:DABA, also called after mode change) does the following (certain):

1. increments usage count and sets G+0x62 bit 11;
2. frees 2D command list buffers in mini-VDD and switches `BITBLT` back to MMIO;
3. sets “DirectDraw active” (G+0x5A bit 27);
4. waits for chip idle and clears bit 22 of register 0x2C04 (256 KB area);
5. fills `DDHALINFO` and calls function at P+0x0C.

`DestroyDriver` reverses these changes: restores GR2A, clears bit 27, enables 256 KB area and 2D command list if enabled in registry.

**Effect of “DirectDraw active” flag.** Before every accelerated GDI operation, `.drv` waits for current command list transfer to end and whole chip to idle. `deBeginAccess` (1008:8A1A), callback called by DIB engine before each software access to video memory, does the same. Without DirectDraw, this callback waits only for chip idle (certain).

**“Engine busy” byte (G+0x88).** `.drv` writes 0xFF during glyph drawing loops and some blits; HAL during Lock, Blt, and DrawPrimitives2; both write 0 when done. Neither reads it. Mini-VDD passes the byte address to Microsoft VDD with `Set_Sleep_Flag_Addr` (certain), so VDD does not switch display (e.g. to full-screen DOS) while the byte is nonzero (probable from service semantics). Any program asking through private escape (code 0x6C) also gets the address.

**VDD API.** `.drv` calls entry point from G+0x02 with EAX = 0x83, subfunction in ECX, argument in EDX (certain). Call reaches mini-VDD `REGISTER_DISPLAY_DRIVER`. After mode setting, `.drv` passes busy byte and flag word addresses plus linear MMIO and framebuffer addresses; subfunctions 8, 9, and 0xC handle 2D command list buffers. Full subfunction table is in mini-VDD section.

**Private escape.** Codes 0x64–0x6D in `CONTROL` (1000:B294) return linear addresses: MMIO, flag words, G+0xDD, busy byte, and device structures. Probably used by Trident tools, not HAL.

### Waiting for chip

| Function | Waits until |
| --- | --- |
| 1000:4B9B | whole chip is idle: 0x2800 & 0xC1FF77FF = 0x80AA02FF |
| 1000:4ADF | (only if G+0x5A bit 6) 0x2120 bit 2 = 1; then command list transfer ends (0x2370 bit 8 = 0, only if G+0x62 bit 15); then same as 4B9B |
| 1000:4CD5 | checks same as 4ADF once and returns result; used by `MOVECURSOR` |
| 1000:4C0B | 0x2120 bit 2 = 1; used during mode setting and return from DOS |

All waits are unbounded, unlike the HAL. While polling, they clear GR2A bit 0 if it was set, then restore it; after the HAL loads, the bit stays cleared (certain). The bit's meaning is unknown. The hypothesis that it controls the write queue is disproven: the queue works without it (`ENGTEST` q).

The idle pattern in 0x2800 is stricter than the HAL's, which checks only bits 0 and 31. It requires ones in bits 0–7, 9, 17, 19, 21, 23, and 31, and zeros in bits 8, 10, 12–14, 16, 18, 20, 22, 24, and 30. `.drv` checks this before every software access to video memory, so the pattern also covers the 2D engine (probable).

### 2D paths

**MMIO (default).** The driver writes parameters to 2D registers (0x2125–0x215C), then the operation code to 0x2124 (certain). It does not check engine status or queue space, assuming the chip accepts or stalls the write (probable). The 256 KB area (below) may help. 8×8 patterns and monochrome data (glyphs, mono bitmaps) go through window 0x2180–0x21FF. The driver writes up to 32 words there at a time and starts the next batch again at 0x2180, so the window acts as a data port (certain as to writes).

**2D command list (disabled by default).** It is enabled only by `2DAGPCmdListOn` = 1, which the INF does not set. The mini-VDD must also allocate buffers, G+0x62 bit 15 must be set, and DirectDraw must not be active (certain). Packets use the same format as the HAL (`0x7F88iiiM` and value, NOPs to 16 B).

The driver has two 4 MB buffers and alternates between them (certain):

1. Before starting a new list, it waits for the previous one to finish (4ADF).
2. Starts the list with writes: 0x236C = 0xF0000000, length to 0x234C, address to 0x2350, 0 to 0x2354, 0xB0000 to 0x2368. The HAL writes 0xA0000 or 0xA0001 to 0x2368.
3. Swaps buffers.

So at most one list is in flight. `DIBTODEVICE` and `STRETCHDIBITS` wait immediately after starting, so the list does not help those operations.

**What is accelerated** (probable from code structure; details need to be documented):

| Export | In hardware | To DIB engine |
| --- | --- | --- |
| `BITBLT` | color and pattern fills, copies in video memory, mono bitmap expansion, ROPs from jump table | destination outside video memory, palette translation, device BUSY bit, Windows in background, `GraphicEngineDisable` |
| `EXTTEXTOUT` | glyphs through data window 0x2180 | other cases |
| `OUTPUT` | styles 4, 5, 18, 22, 80, and 81: scanlines, lines, polygons, scanline series | other styles |
| `DIBTODEVICE`, `STRETCHDIBITS` | some cases | rest |
| `STRETCHBLT`, `DIBBLT`, `BITMAPBITS` | none | all, after waiting for chip |

While doing its own blit, `.drv` sets the BUSY bit (0x10) in the screen device flags and redirects DIB engine operations on a device with this bit set to the DIB engine itself. In keeping with the DIB engine convention, DirectDraw also sets this bit while an application holds the screen surface locked (probable).

### Mode setting, DOS, and hidden registers

- The mode-setting function (1008:3066) programs, among others: SR11 = 0x92 (also set by HAL `EnableAGPAdjust`), 0x2126 = 1 or 3 with `InternalBusIs128`, CR39, SR7A, SR7C, SR7D, SR7E, and CR91 (certain; bit meanings unknown).
- Hidden registers: 0x2804 = 0x19980824; key pair 0x2F70/0x2F74 (the same two values the HAL writes in sequence to 0x2FFC before every write); 0x2F00 = 0, 0x2F04 = 0x80000800, 0x2F08 = 0x550200. The same constants as in the HAL reset go to 0x2F40–0x2F50 (certain).
- **256 KB area.** The driver takes 256 KB from the start of free video memory, writes 0x2F00 = address/16, 0x2F04 = 0x3FFF (size/16 − 1), 0x2F08 = 0x882000, and sets bit 22 of 0x2C04 (certain). The area is enabled only when DirectDraw is inactive and is disabled by `PCICmdListOff` = 1. At each mode set (1000:4506), `.drv` carves the area from the start of free memory (DGROUP:0x2D55 = G+0x38, then G+0x38 += 256 KB); when space runs out, it sets `PCICmdListOff` itself. The DirectDraw heap begins after the area (on the Tecra, area at 0x180C00, first surface at 0x1C0C00). A mode set while a DirectDraw object exists leaves initial values (0x80000800, 0x550200) in 0x2F04/0x2F08, so they must be rewritten before enabling (certain, code and Tecra). This is the register write queue (0x2F00–0x2F08 row in register table; certain from `ENGTEST` q).
- INT 10h: before the BIOS sets a mode (AH = 0), `.drv` prepares the chip (1000:2194), unless Windows is in the background (certain).
- INT 2Fh 4001h and 4002h: switching to background (full-screen DOS) sets G+0x56 bit 0. Returning sets the mode and engine state again (certain).

### Implications for a new HAL

1. When DirectDraw is active, `.drv` waits for command list transfer completion and engine idle before every access to the chip. The new HAL can therefore return from calls with a list still executing, like the original (certain).
2. `.drv` does not know about buffers the HAL has queued but not yet started. The new HAL must not start them outside its calls (e.g. from a timer or interrupt), because that could coincide with GDI writing 2D registers. The DirectX runtime holds Win16Mutex during HAL calls that touch the chip, so there is no race with GDI (certain, measurement 13 Dec 2026, `docs/06`).
3. In windowed applications every GDI operation waits for all chip work, so the longer the HAL queue, the longer GDI stalls. Full-screen games do little GDI work.
4. The new HAL should fill G+0x10D only for an active “dual port” area and set G+0x88 busy byte while working with the chip. This byte determines whether VDD switches the display (e.g. to DOS) during register writes (mini-VDD section).
5. `2DAGPCmdListOn` will not help games because the 2D list is disabled when DirectDraw is active. On the desktop it allows at most one list in flight.

## Mini-VDD `tvdd9910.vxd`

Findings from full decompilation (210 functions). The VxD was flattened by `tools/le2flat.py` and loaded into Ghidra at 0xC0000000 with `tools/ghidra/VxdSetup.java`, which converts VxD service calls (INT 20h) into named calls. Addresses below are linear in this image. Mini-VDD function names come from DDK numbering, also used by open-source vmdisp9x (MIT); table slot is number × 4. I checked consistency with the code for power management and `GET_NUM_UNITS`.

### Startup and function table

At mini-VDD initialization (certain):

- reads VMM version, CPUID(0) result, and chip ID from SR0B (must be 0xF3) and SR09 (revision). Revisions 0x60–0x67 (and some 0x70–0x77) are treated as 0x9910; the Tecra has 0x63. Revisions 0x80–0x87 are treated as 0x8820. Only these two chips have mini-VDD paths that wait on register 0x2120;
- calculates a checksum for part of its own code for some older revisions (purpose unknown);
- gets the mini-VDD table from VDD (VDD service `Get_Mini_Dispatch_Table`) and writes its functions into it.

| No. | DDK function | Address | What it does |
| --- | --- | --- | --- |
| 0 | `REGISTER_DISPLAY_DRIVER` | 0xC0007000 | private API for `.drv` (below) |
| 1 | `GET_VDD_BANK` | 0xC0009000 | not analyzed |
| 4, 5 | `PRE_HIRES_TO_VGA`, `POST_HIRES_TO_VGA` | 0xC000900A, 0xC0009378 | transition to and return from full-screen DOS (below) |
| 11, 12 | `ACCESS_VGA_MEMORY_MODE`, `ACCESS_LINEAR_MEMORY_MODE` | 0xC00000DD, 0xC0000145 | sets and clears G+0x56 bit 10 |
| 13, 14 | `ENABLE_TRAPS`, `DISABLE_TRAPS` | 0xC0009467, 0xC0009487 | not analyzed |
| 19 | `VIRTUALIZE_SEQUENCER_OUT` | 0xC00094C9 | only for chip ID 0xF339, not XP |
| 26 | `DISPLAY_DRIVER_DISABLING` | 0xC00077D9 | disables traps (calls no. 14) |
| 29 | `POST_CRTC_MODE_CHANGE` | 0xC000754D | not analyzed |
| 49 | `GET_NUM_UNITS` | 0xC0007587 | returns 1 unless a Windows registry setting says otherwise |
| 52–55 | `SET`/`GET_ADAPTER_POWER_STATE(_CAPS)`, `SET`/`GET_MONITOR_POWER_STATE(_CAPS)` | 0xC000053B, 0xC00003D2, 0xC00003F0, 0xC00003EA | Windows 98 onward only (VMM ≥ 4.10); D0–D3 states, hibernation also in Windows Me |
| 57, 58 | `I2C_OPEN`, `I2C_ACCESS` | 0xC0003BF0, 0xC0003DBF | Windows 98 onward only |

The mini-VDD has no `MAKE_HARDWARE_NOT_BUSY` function (no. 15). VDD therefore does not ask it whether the engine is busy before switching the display, and relies on busy byte G+0x88 instead (below).

### Private API for `.drv`

`.drv` calls VDD with EAX = 0x83, subfunction number in ECX, and argument in EDX. VDD forwards the call to function no. 0 (probable: this is how the mechanism works according to DDK; I did not examine VDD code). It converts 16:16 mini-VDD addresses to linear (`Map_Flat`) and stores them (certain):

| ECX | Argument from `.drv` | What mini-VDD does |
| --- | --- | --- |
| 0 | number | stores it; an extra BIOS call on transition to VGA depends on it |
| 1 | address G+0x88 | passes the address to VDD once using `Set_Sleep_Flag_Addr` |
| 2, 0x20, 0x21, 3, 0xE | addresses G+0x56, G+0x5A, G+0x5E, G+0x62, G+0x66 | stores, then reads and changes bits (table below) |
| 0xF, 0x10 | linear MMIO (G+0x4C) and framebuffer (G+0x20) addresses | stores; through MMIO waits for engine and writes VGA registers (same offsets as ports) |
| 8 | — | allocates two 4 MB buffers in AGP aperture (VMM `_GARTReserve` and `_GARTCommit` services, only with VMM > 4.02) and returns their linear and physical addresses |
| 9 | — | creates data selectors for those buffers |
| 0xC | — | frees buffers |
| 0xA | offset in EDX, physical framebuffer address in ESI | calls VxD device service 0x4A with type 2 for memory from the offset to the end of the mapped area. This is probably enabling framebuffer write-combining through MTRR (to check) |
| 0xB | — | when GR5B bit 0 = 0, clears GR33 bit 4 (meaning unknown) |
| 4, 5, 0xF0 | — | loads and unloads `thotkey.vxd` through VXDLDR (probable) |
| any other value | ECX = size, EDX = physical address | maps physical memory, creates a system-machine LDT selector, and reports it to VDD (`Register_Extra_Screen_Selector`). Returns the linear address in EDX and selector in EAX. This is how `.drv` gets selectors for framebuffer, second memory area, and MMIO (1008:3516, 1008:361C) |

**`.drv` flag word bits changed by mini-VDD** (certain unless noted):

| Bit | When | Who reacts |
| --- | --- | --- |
| G+0x56 bit 10 | set from `ACCESS_VGA_MEMORY_MODE` through `ACCESS_LINEAR_MEMORY_MODE`, when VDD gives a DOS machine access to VGA memory | HAL: Lock returns `DDERR_WASSTILLDRAWING`, and the function reading 0x2120 first sets GR06 = 5 |
| G+0x56 bit 5 | set in D3, cleared in D0 | `.drv` checks it in `REENABLE` |
| G+0x5E bit 9 | on every adapter power state change | `.drv` in `REENABLE`, `VALIDATEMODE`, and display switching (details not analyzed) |
| G+0x5E bit 17 | before transition to VGA and for `Begin_Message_Mode` (system blue screen) | `.drv` during display switching (1008:9134, 1008:9FB2) |
| G+0x5E bit 15 | Windows 95 only, after wake | not analyzed |
| G+0x5A bit 16 | read by `SET_MONITOR_POWER_STATE` | — |
| G+0x62 bits 2, 3 | read by `PRE_HIRES_TO_VGA`; when set, they add BIOS calls on transition to VGA (probably depends on active display) | — |

For completeness: HAL Lock returns `DDERR_SURFACELOST` when G+0x56 bit 0 is set (Windows in background).

### Transition to full-screen DOS

On XP, `PRE_HIRES_TO_VGA` does the following (certain):

1. sets G+0x5E bit 17;
2. waits for bit 2 of register 0x2120, up to 65,535 reads;
3. clears CR59 bit 1, writes 0x04000000 to 0x216C, and waits again for 0x2120 bit 2;
4. zeros 300 KB from the beginning of the framebuffer;
5. saves VGA register indices and calls the BIOS.

The mini-VDD does not wait for command list transfer completion (0x2370) or the 0x2800 idle pattern. The busy byte set by the HAL during its calls therefore protects against a switch in the middle of work. However, lists sent earlier may still be executing (probable; needs checking to see if this is a practical problem).

### Power management

- **Windows 98** (`SET_ADAPTER_POWER_STATE`): on D3, saves card state through VBE 4F04h and sets G+0x56 bit 5. On D0, restores state using the same VBE function and clears the bit. D1 and D2 change only display output bits (certain as to calls; bit meanings probable).
- **Windows 95** (VMM < 4.10) lacks these functions. The mini-VDD then hooks `WM_POWERBROADCAST` (`SHELL_HookSystemBroadcast`). Before sleep it waits for 0x2120 bit 2 and writes 0x04000000 to 0x216C. On wake it resets 0x2126, 0x2C04 = 0, 0x2804 = 0x19980824, key 0x2F70/0x2F74, 0x2F00 = 0, 0x2F04 = 0x80000800, 0x2F08 = 0x550200, 0x2F40–0x2F50, and CR3A (0x34 and 0x30, twice). The Tecra with Windows 98 does not use this path. It is the shortest known list of registers to restore for the engine to work after power loss (probable).

### `DeviceIoControl`

| Code | Action |
| --- | --- |
| 0x8002 | HAL command list buffers in AGP (below) |
| 0x10000002–0x10000005, 0x10000010, 0x10000020, 0x10000021 | private: including I2C (same functions as table entries 57 and 58). HAL calls only 0x8002 on `TRID9910.vxd` handle, so these are probably for Trident utilities |
| 0, 0xFFFFFFFF | open and close handle |

**IOCTL 0x8002** (0xC0000CCB, certain). Input and output buffer are the same structure of five dwords:

| Offset | Field |
| --- | --- |
| +0x00 | requested size in MB (input) |
| +0x04 | 1 if less than requested was allocated |
| +0x08 | allocated size in MB |
| +0x0C | linear address of area |
| +0x10 | area address in AGP aperture |

1. The mini-VDD frees the area from the previous call, if any.
2. Reserves MB × 256 pages in the aperture (`_GARTReserve`). If that fails, reduces the request by 1 MB and retries until successful or zero.
3. Commits (`_GARTCommit`) the entire reserved area.

Memory type is 1 if CPUID(0) returns EAX = 1 (old processors), otherwise 2. These values are probably flags for uncached and write-combining GART memory, so on the Tecra Pentium III-M the area would be write-combining. With VMM < 4.03 (Windows 95 without AGP), the VxD allocates nothing.

### Implications for a new driver

1. The new HAL can leave IOCTL 0x8002 unchanged or request a different size. The VxD reduces the allocation itself if the aperture is too small (certain).
2. The mini-VDD knows nothing about HAL command lists. Before switching to DOS it waits only for 0x2120 bit 2 and the busy byte. The new HAL should keep G+0x88 busy while writing registers, like the original. Check on the Tecra whether switching to DOS during a running list causes problems.
3. Lock with G+0x56 bits 10 and 0 set must fail, as in the original. Otherwise an application would write to video memory while VDD has remapped it for DOS.
4. The mini-VDD enables framebuffer write-combining at `.drv`'s request (subfunction 0xA). The new HAL need not do this itself, but it is worth checking on the Tecra whether MTRR is actually set (probable).

## Where the original loses performance

Items 1–7 are code findings, 8–10 are measurements. Items 1 and 2 were checked with Tecra measurements (`DDTEST` and `D3DBENCH` in `measure` mode, `docs/05`); confirm the others before changing behavior in a new driver. Order is my estimate of impact.

| # | Problem | Effect | What a new driver could do |
| --- | --- | --- | --- |
| 1 | **Every Lock drains the whole pipeline.** Lock closes the command buffer and waits for transfer completion and 3D idle, regardless of which surface the application locks. Measured on Tecra (`docs/05`): outside D3D, Lock takes about 15 µs in the HAL even with an idle chip and returns “not handled” (DirectDraw calculates the surface address), so all that time is waiting (fixed in N1). With full-screen D3D, texture Lock costs 0.2–0.8 ms per frame, even for an unused texture; back buffer Lock takes 1.3 ms. Earlier “texture Lock 15 ms, exactly 60 fps” measurement was a test error: triangles in that frame were drawn with a 256×256 texture reduced to 10×10 px, about 16 ms of chip work (corrected 13 Dec 2026). Waiting for 0x2120 bit 2 in Lock costs nothing (E2 experiment, `docs/05`). | Full-screen D3D: writing a texture during a frame stalls the CPU until the chip finishes, a few percent of frame time. | Track which surfaces are used by submitted buffers (completed-buffer counter) and wait only for those; small gain unless the app locks many surfaces per frame. |
| 2 | **Clear drains the pipeline** before and after putting a fill into the command list, but only in a context whose render target is not screen-sized, i.e. windowed (item 8; certain, code and measurement). Full-screen `DrawPrimitives2` with Clear alone takes 67 µs. Blt adds a blit to the list but, without a D3D context or in a window, closes the buffer after each blit and waits for idle before starting the next; after fill (and after copy with D3D) it adds two 1×1 blits (`docs/06`). Measured: a 256×256 blit in video memory waits in the HAL for completion (fill 162 µs, copy 497 µs in application, nearly all in Blt callback). In windowed `D3DBENCH`, Blt to 640×480 screen takes 2.2 ms, all in HAL. | At the start of each frame CPU and GPU stop working in parallel. | Put Clear and Blt into command list without waiting; keep dummy blits until testing shows they are unnecessary. |
| 3 | **Hardware vertex fetch is disabled by default**, and unavailable at all for vertices in application memory. With `VertexBufEnable` = 1 (`docs/05`), measured 11.7 ms instead of 1 ms in vb test, and about 7 s stall in fill. These times have not been attributed to a specific packet. | CPU copies every vertex, calling a function through a pointer for each triangle. | Copy application vertices in batches to a private AGP buffer and render from it using fetch (indices instead of data). |
| 4 | **Busy-wait polling of MMIO.** All loops continuously read status registers, with a limit of up to 5 million reads. | CPU does no useful work, and each bus read takes a long time. | Wait less often (item 1); where necessary, check a memory counter instead of a register if the chip can write one. |
| 5 | **Multipass rendering** resubmits all geometry on every pass. | On path B this means copying vertices twice. | With hardware fetch, the second pass costs only indices. |
| 6 | **No OpenGL ICD in Windows 98.** | OpenGL games run in software or not at all. | Separate stage: custom ICD, e.g. based on Mesa with a backend for this chip. |
| 7 | **GDI waits for the entire chip while DirectDraw is active.** `.drv` normally programs 2D via MMIO without waiting, but with a DirectDraw object it waits for command list completion and engine idle before each GDI operation and DIB engine access, without a timeout. The 2D command list is disabled in this state. | In windowed apps, GDI stalls until 3D finishes. On desktop without DirectDraw, 2D is light. | Avoid unnecessarily lengthening the HAL queue in windowed mode; measure GDI cost with D3D active. Changing `.drv` behavior would require a custom `.drv`. |
| 8 | **In windowed mode, Clear and EndScene wait for the whole chip.** ContextCreate (0xB00BEDE0) treats a context as full-screen (+0x284 field) only if the render target matches screen mode size. Otherwise Clear (0xB00F7DE0, before and after fill) and EndScene (`D3DRENDERSTATE_SCENECAPTURE` = 0, 0xB00BDCAE) close the list, submit all pending work, and wait for chip idle; BeginScene and every `DrawPrimitives2` also force the entire state to be resent (bit 31 of field +0x3C, meaning probable). Measured (`D3DBENCH`, `docs/05`): windowed call including EndScene takes as long as 2000 triangles (3.2 ms), calls containing triangles alone take 13 µs (certain). | In a window, CPU and chip never work in parallel: 2000 triangles take 8.0 ms per frame vs 4.2 ms full-screen. | Do not wait in `DrawPrimitives2`; synchronize only at screen Blt, Lock, or GDI operation (item 7). E1 experiment (`docs/06`, field +0x284 = 1 in window): windowed `tris` 6.7 ms instead of 7.9 ms, `vb` 6.7 instead of 9.7 ms, same image (certain). |
| 9 | ~~A texture change costs the chip about 16 µs.~~ Corrected 13 Dec 2026 (`docs/05`, “3D diagnosis”): texture change costs 1.7–2.2 µs, of which about 0.7 µs is about 15 state register writes and a sequence to 0x2D50 (23 ns per list word). Earlier 16 µs was 10×10 px triangles with the full 256×256 texture and no mipmaps (about 8 µs each; 1.4 µs with mipmaps). The original sends only changed register groups, without waiting (certain). | Scenes with hundreds of texture changes per frame lose up to about 1 ms. | Send only registers that actually changed (currently the whole texture group); gain about 0.5 µs per change. |
| 10 | **Full-screen queue can hold up to 4 frames.** Flip waits only for a free slot; with vsync, Lock at the end of test waits exactly 4 refreshes (certain). | This does not reduce throughput but adds up to 4 frames of input-to-display latency (67 ms at 60 Hz). | Limit queue to 2–3 frames, configurable in registry. |

What the original does well and is worth keeping:

- On path B it submits only new vertices when consecutive triangles share an edge.
- It culls back faces before copying, avoiding their transfer cost.
- It collects state changes in shadow registers and sends only changed groups.
- With command lists it can insert a screen buffer switch into the list (hidden register 0x2F10 with value | 0x28000000), instead of waiting on the CPU.

Items 1–4 concern only the Direct3D and DirectDraw HAL. The good news is that they can be fixed in a new HAL while initially keeping the original `trid9910.drv` and mini-VDD.

## Remaining questions and method

**Open questions**, in the order needed for the first new HAL version:

| Area | Where in original | Why |
| --- | --- | --- |
| ~~Texture and combiner registers 0x2D00–0x2DD8~~ | described as black box in G1 stage (`docs/08`) | |
| ~~Vertex format bits (path B)~~ | described in G1 (`docs/08`); path C component layout remains (context field +0x4E8, nibble array +0x41C…+0x420) | data format for chip |
| Bits 21–22 of `0xFF8…` words and codes 0x4600/0x7000/0x3800 | path B and C emitters | full primitive command description |
| Screen buffer switching | function 0xB00B4BCE, hidden register 0x2F10 | flip without waiting |
| GART driver `vgartd.vxd`: how it handles `_GARTReserve`/`_GARTCommit` and aperture size (IOCTL 0x8002 in `tvdd9910.vxd` already described) | `vgartd.vxd` | custom command and vertex buffers |
| GDI 2D acceleration: exact cases in `BITBLT` (ROP table), `DIBTODEVICE`, `STRETCHDIBITS` | `trid9910.drv`, 1028:0110, 1000:5E60, 1000:510A | stage 2: faster 2D in Windows |
| VxD device 0x4A (subfunction 0xA): is it MTRR and framebuffer write-combining? | `tvdd9910.vxd`, Tecra test | CPU write cost to video memory |
| ~~Win16Mutex during HAL calls~~ | resolved by measurement: held in all engine callbacks (`docs/06`) | |
| GR2A bit 0, 0x2800 pattern, register 0x2804 | Tecra experiments | full sync description (256 KB area resolved: write queue, `ENGTEST` q) |
| `ZDualPort`, `TDualPort`, FB+16 MB area | D3D initialization (0xB00BCAD0) | memory layout at 16 MB |

**Method.**

1. Static analysis in Ghidra, as so far. I record results as register and behavior descriptions, without copying Trident code.
2. Experiments on the Tecra. A small Windows 98 test program will write packets to a command buffer and read the framebuffer result. This will confirm meanings of bits that code does not settle.
3. Measure before changes: several games from the exception list and a synthetic test with the original driver and registry switches (e.g. `VertexBufEnable` = 1), to determine which issue above costs the most.

**First stage of the new driver.** A new `trid9910.dll` with the same `DriverInit` entry point and the same G structure. Keep the original `trid9910.drv`, `tvdd9910.vxd`, and `vgartd.vxd` unchanged for now. This makes replacement a one-file change, and rollback means restoring the backup. Write code from scratch based on the register descriptions; DDI headers (`ddrawi.h`, `d3dhal.h`) can come from the Wine project rather than Microsoft's DDK.
