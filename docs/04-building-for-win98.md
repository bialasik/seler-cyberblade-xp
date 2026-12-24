# Building a new HAL for Windows 98

How to build your own `trid9910.dll` on a modern computer (macOS, Linux) so Windows 98 accepts it as a DirectDraw/Direct3D HAL. For now this covers only the 32-bit DLL. Toshiba's 16-bit driver and VxD remain unchanged (`docs/03-win98-driver-analysis.md`, “First stage of the new driver”).

## Win98 requirements for the HAL

The requirements come from the original `trid9910.dll` (PE header, certain) and vmhal9x, an MIT-licensed HAL for Win9x that works the same way. `tools/pe9x.py check` checks them automatically. The original passes this check.

| Property | Original | New DLL | Why |
| --- | --- | --- | --- |
| Format | PE32, i386, DLL | same | |
| Base | 0xB00B0000 | 0xB0400000 (`BASE` variable) | shared region 0x80000000–0xBFFFFFFF; different base because the proxy also loads the original |
| Sections | all except `.reloc` have `IMAGE_SCN_MEM_SHARED`; no `.bss` | same (`pe9x.py fixup` after linking), but with `.bss` | HAL callbacks can be called from any process, so code and data must be shared (likely; vmhal9x README requires the same); whether Win98 handles shared `.bss` correctly needs confirmation on the Tecra |
| Import table (IAT) | in `.idata` with write permission | `pe9x.py fixup` grants write permission | loader writes to it; GNU ld makes `.idata` read-only |
| OS/subsystem version | 4.0 / GUI 4.0 | 4.0 / GUI 4.0 | Win9x rejects images with a newer subsystem version |
| Relocations | present | present (`--enable-reloc-section`) | |
| TLS | absent | absent | Win9x does not support static TLS in dynamically loaded DLLs |
| Export | `DriverInit`, ordinal 1, undecorated, `stdcall` (`RET 4`) | same (`trid9910.def`) | name and entry point are supplied by `.drv` through `DD32BITDRIVERDATA` |
| Imports | KERNEL32, USER32, ADVAPI32, DDRAW, WINMM | KERNEL32, USER32 | anything outside this list (e.g. msvcrt) is reported as an error by `pe9x.py` |
| CRT | MSVC 5.0, static | none (`-nostdlib`, `crt.c`) | newer MinGW CRTs import functions unavailable in Win98 |

The original also imports functions for 32-to-16 calls (`ThunkConnect32`, `K32Thk1632Prolog/Epilog`, `MapSLFix`, `UnMapSLFixArray`). mingw-w64 does not include them in its `kernel32` import library. If needed, create a custom import library from a `.def` file (`dlltool`).

## Tools

| Purpose | Tool | Notes |
| --- | --- | --- |
| 32-bit HAL (`.dll`) | MinGW-w64 GCC for i686, `brew install mingw-w64` | vmhal9x is built this way; checked with mingw-w64 14.0.0 and GCC 16.2.0, 1.4 GB installed |
| Post-link step and check | Python 3, `tools/pe9x.py` | no dependencies |
| 16-bit `.drv`, VxD | Open Watcom | only at stage 4; MinGW does not create NE or LE files |
| DDI headers (`ddrawi.h`, `d3dhal.h`) | Wine (LGPL) or mingw-w64 | proxy does not need them; check after installation whether mingw-w64 has Win9x versions |

Why not Open Watcom for the DLL: GCC optimizes 32-bit code better, and performance matters in the HAL (`DrawPrimitives2`, vertex copying). Why not MSVC 6: it does not run natively on macOS or Linux and is not free.

## Compiler flags

All are in `hal/Makefile`.

- `-march=pentium2`: no SSE. The Tecra has a Pentium III-M, but whether Win98 SE preserves XMM registers during task switches needs checking on hardware. `make check` stops the build if SSE/AVX registers appear in the code.
- `-ffreestanding -nostdlib`, `-fno-tree-loop-distribute-patterns`: no standard library. GCC will not turn loops in `crt.c` into a call to `memcpy` itself.
- `-fno-common`: each global variable has one definition (in `.data` or `.bss`).
- `-Wl,--entry,_DllMain@12`: custom entry point instead of CRT startup.
- `-Wl,--subsystem,windows:4.0`, `--major-os-version,4`: versions matching the original.
- `-Wl,--disable-dynamicbase,--disable-nxcompat`: Vista+ flags unknown to Win98 (vmhal9x does the same).
- `-lgcc`: 64-bit division and stack checking (`___chkstk_ms`) without CRT.

## Build

```sh
brew install mingw-w64        # once
cd hal && make                # build/trid9910.dll + pe9x.py check
```

## First Tecra test: proxy

Stage 1 of the plan (`docs/02-windows-98-plan.md`). The new `trid9910.dll` loads the original saved as `tri9910o.dll` and forwards `DriverInit` to it. Each call appends a line to `C:\TRIDHAL.LOG` and to the debugger (`OutputDebugString`). If dxdiag works as before the replacement and the log has an entry, Win98 accepted the DLL from our toolchain.

1. Restart in MS-DOS mode: a DLL in use cannot be replaced in running Windows.
2. `cd C:\WINDOWS\SYSTEM`, `copy trid9910.dll trid9910.bak`, `ren trid9910.dll tri9910o.dll`.
3. Copy `hal/build/trid9910.dll` to `C:\WINDOWS\SYSTEM`.
4. Start Windows, then dxdiag: DirectDraw and Direct3D tests. Check `C:\TRIDHAL.LOG` (full log only with
   `[hal] log=1` in `HAL.INI`, otherwise just a start error).
5. To restore the original, again use MS-DOS mode: `del trid9910.dll`, `ren tri9910o.dll trid9910.dll`.

Check in this test:

- Whether a `DriverInit` result of 0 safely disables the HAL. The proxy returns this when it cannot find the original.
- Which process context DirectDraw calls `DriverInit` in, and whether the original loaded by the proxy stays alive as long as the proxy.
- Whether base 0xB0400000 conflicts with another DLL in the shared region. Both libraries have relocations, so a collision should not prevent loading.

The emulator (86Box with Win98 SE) does not have a CyberBlade XP. At most, it is suitable for checking whether Win98 loads the DLL (`LoadLibrary` from a small test program), not for HAL testing.
