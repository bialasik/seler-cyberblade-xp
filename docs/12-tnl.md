# Hardware T&L on CyberBlade XP (updated 17.12.2026)

**Conclusion for the Tecra 8200, 1023:9910 rev. 63, subsystem 1179:0001.**
Trident claims adaptive sharing of T&L with the CPU even for the **discrete
CyberBlade XP**. Our earlier conclusion that this revision probably lacked a
usable unit was too strong. Which operations the silicon implements and how
to enable them remain open questions. The 9910 HALs examined expose no hardware
T&L in Direct3D. We keep geometry on the CPU and leave HAL capabilities unchanged.

The [plan for detecting functions the driver omits](22-detecting-tnl-on-the-9910.md)
distinguishes the physical presence of circuitry from the ability to activate it.
It also reinterprets old 7FD5 readings and gives criteria for detecting division
by W, mixing of axes and lighting.

**New lead in Win98 6077.** [Document 18](18-xp2-and-viewport-6077.md) describes six
viewport and depth coefficients sent via 7FD6. Earlier Tecra trials did not cover
this variant. How hardware uses the data remains unknown.

**Comparison with XP4.** [Document 19](19-xp4-tnl.md) shows how XP4 separates the
vertex program, constants and viewport. Fields B6h–BBh follow the same order as
the six 7FD6 values in 6077. Differences in the D3D XYZ path include the sign of
the Y scale. This supports the screen mapping hypothesis but leaves matrix and
lighting support on the 9910 unresolved.

[Further analysis of the drivers and Tecra 8200 VBIOS 1.70](17-tnl-driver-and-vbios.md)
also covers the desktop Blade XP, HAL handling of normals, OpenGL paths and
9910 startup code from Toshiba system update 1.60.

## Sources

- **Trident Microsystems, CyberBLADE XP, Product Brief, November 2001**,
  user-supplied `cyberbladexp.pdf`, p. 1, right column, last bullet under
  “DirectX 7.0”. The manufacturer states “Adaptive sharing of transform
  & lighting processing with CPU”. The “NOTEBOOK SOLUTIONS–discrete” heading,
  XP logo and diagram on p. 2 identify a discrete mobile processor. A separate
  item covers setup input formats. This directly claims cooperation on T&L
  without specifying the division of labor, PCI ID or revision. The brochure
  covers Pentium 4 notebooks. Page 2 lists two specific documents to locate,
  the Technical Reference Manual (TRM) and Software Programmer’s Guide (SPG).
  SHA-256 of the supplied PDF
  `2e869a29cba0a381409514386de57ed03f9c370bacf10442f3cffa83cf045c53`.
- [ALi and Trident, M1644 Product Brief, version 0.61, pp. 1–2](https://device.report/m/eadba6cfbe469d681b85fd273015f84c45decef951489175e30bb471b4f61e2b.pdf#page=1).
  The introduction does claim a hardware T&L unit in the CyberBlade XP core
  integrated into the M1644 bridge. Page 2 lists setup, shading and vertex
  formats among other features. It gives no programming interface or revision
  details. One example is the M1644M in the
  [Portégé 2000 service manual](https://macdat.net/files/pdf/toshiba/service_manual/portege_2000.pdf#page=17).
- [Trident's 2002 annual report, Products section](https://www.sec.gov/Archives/edgar/data/859475/000089161802004457/f84573e10vk.htm)
  distinguishes discrete CyberBlade XP with external memory, XPm, CyberALADDiN-T
  with an XP core and CyberALADDiN-P4 with an XP2 core. It explicitly mentions
  a hardware vertex shader for XP4.
- The [CyberALADDiN-P4 description in the YJFY archive](http://www.yjfy.com/A/ALI/mainboardchipset/cyberaladdin-p4.htm)
  mentions a “partial hardware Transform and Lighting (T&L) unit” in M1672.
  This describes an integrated chip. The copy reads `XP?`. We identify the core
  as XP2 based on Trident's report above. M1671 in that report refers to the ALi
  bridge core used in the design. We cannot directly attribute the partial-unit
  claim to the 9910.
- The [technical appendix to the Trident–XGI agreement, pp. 27–29](https://contracts.justia.com/companies/trident-microsystems-inc-38452/contract/887617/)
  attributes adaptive work sharing with the CPU to XP2 without specifying which
  operations the GPU performs. For XP4 it lists transformations, vertex blending,
  lighting and texture coordinate generation separately in the vertex shader.
  Such a program can implement classic T&L without a dedicated fixed-function unit.

## Measurements on the Tecra

`TNLCAPS.EXE` calls `IDirect3D7::EnumDevices` without creating a context or
switching modes. The Win98 SE result in `work/tl/tnlcaps.txt` shows HRESULT 0
and two devices.

| Device | dwDevCaps | HW rasterization | HW T&L | VertexProcessingCaps | Lights | Blending matrices |
| --- | --- | --- | --- | --- | --- | --- |
| RGB Emulation | 0x00000551 | 0 | 0 | 0x3F | 0xFFFFFFFF | 4 |
| Direct3D HAL | 0x000ABE51 | 1 | 0 | 0x3F | 0xFFFFFFFF | 4 |

There is no separate `IID_IDirect3DTnLHalDevice`. The [D3DDEVICEDESC_V1 documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3ddevicedesc_v1)
explains how the runtime assembles data for applications. Our main check is
`dwDevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT` (0x00010000). Here the API's
light and matrix counts and `dwVertexProcessingCaps` include software capabilities.
Querying only the regular HAL in D3DBENCH would not rule out a separate device.

## Binary comparison

Two local Windows 98 versions ([docs/03](03-win98-driver-analysis.md)) and
eight NT packages from the Microsoft Update Catalog. The table links to specific
releases. Versions follow the adapter names in the INF. We compare default DLL
structures. The runtime measurement above applies only to the Tecra. DP2 is the file
offset of the dispatch table in the DLL. The last column counts distinct addresses
in literal full-mask single-write headers.

| PCI 1023 | Wersja | CAB | DP2 | dwDevCaps V1 | T&L | 0x7F88 |
| --- | --- | --- | --- | --- | --- | --- |
| 9910 | 6.50.6046 | local | 0x467B4 | 0x0002BE51 | 0 | 66 |
| 9910 | 6.50.6077 | local | 0x57158 | 0x0002BE51 | 0 | 66 |
| 9910 | 6.4022 | [1047034](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=20c59293-d24c-4408-9d6e-e863deed59b7) | 0x535A8 | 0x0002BE51 | 0 | 66 |
| 9910 | 5.8126 | [1879556](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=908fd2e4-cda0-42c6-b709-ae5b75d3d755) | 0x5228C | 0x0002BE51 | 0 | 66 |
| 8820 | 6.4230 | [4286389](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=8f62c121-77d9-4e13-84e6-650c21388d6f) | 0x56724 | 0x0002BE51 | 0 | 68 |
| 8820 | 5.9123 | [4286756](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=bd3585b2-fb5e-4ccd-9f06-ef91b3ee0fb2) | 0x57678 | 0x0002BE51 | 0 | 68 |
| 9960 | 6.5103 | [6186057](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=7a38fbad-b058-4b50-9409-0d46a6beac6b) | 0x5D358 | 0x0002BE51 | 0 | 78 |
| 9960 | 5.8399 | [6186108](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=4e788133-e6a2-4bb5-b30e-19b518c45047) | 0x5DC68 | 0x0002BE51 | 0 | 78 |
| 2100 | 6.4823-104 | [5887821](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=b45a806e-f3b2-438d-8c12-9ed00589b8e9) | 0x9E128 | 0x020BBED1 | 1 | 0 |
| 2100 | 6.4823-120 | [6294605](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=1193b63e-4b4f-4d85-b1a5-92fe905da873) | 0x9EBA8 | 0x020BBED1 | 1 | 0 |

**The strongest code evidence** comes from individual Direct3D command handlers.
In eight XP, XP Ai1 and XP2 HALs, DP2 codes 33–36 (`SETMATERIAL`, `SETLIGHT`,
`CREATELIGHT`, `SETTRANSFORM`) share the unknown-command index. Triangle draws,
texture state and Clear have dedicated entries in the same table. Both XP4 versions
have a separate function for each of the four codes. Transform records occupy
68 bytes, consistent with an identifier and a 4×4 matrix. Both XP4 versions also
report 8 lights, 4 blending matrices and `dwVertexProcessingCaps = 0x7F`. In version
6.4823-120, capability initialization writes vertex shader version 1.1 and 114
constants. This proves a separate driver path exists. We have not tested a physical XP4.

**Can we reuse the command encoding?** XP Ai1 adds 0x2D18 and 0x2D1C near texture
state. XP2 also adds 0x2100, 0x212C, 0x2144, 0x2148, 0x214C, 0x2180, 0x2184,
0x2368, 0x2DC4 and 0x2F50. No matrix or light loading sequence is apparent.
XP4 does not even share the set of 0x7F88 literals. Compatibility between its
geometry interface and XP remains unconfirmed. This comparison excludes dynamically
computed addresses, bursts, direct writes and indexed ports. [MMIO readback](08-3d-registers.md)
also has limits because some state registers are write-only.

## Reproducing the comparison

Extract each CAB to its own `work/tl/<number>` directory using
`cabextract -L -d work/tl/<number> work/tl/<number>.cab`. Do not run any files
from the packages. Keep vendor files and analysis results local.

```sh
python3 -I tools/tnlcompare.py work/files/trid9910.dll work/tecra/bak6077/TRID9910.DLL work/tl/*/tridxp*.dll
make -C tools/tecra/bench build/tnlcaps.exe
python3 -I tools/tecra/tecractl.py put tools/tecra/bench/build/tnlcaps.exe 'C:\TRIDTEST\TNLCAPS.EXE'
python3 -I tools/tecra/tecractl.py run 'C:\TRIDTEST\TNLCAPS.EXE'
python3 -I tools/tecra/tecractl.py get 'C:\TRIDTEST\TNLCAPS.TXT' work/tl/tnlcaps.txt
```

The script identifies layouts heuristically. For these packages we also checked
instructions referencing the tables and literals in the x86 disassembly. Recheck
references for other releases. The absence of an EXT constant in 6046 is expected
because this version populates the structure at runtime.

## Programming trials with XP4 commands on the 9910

We ran [TLPROBE](../tools/tecra/bench/tlprobe.c) on the Tecra 8200 under Win98 SE
with HAL 6046 in new mode. Each run returned code 0 in 0.4 s. Code 0 indicates
successful calibration and list completion. The program saves raw readings for
separate assessment of T&L.

### How we identified the packet

In the XP4 driver from package 6294605, the routine at 0x572C4 converts the exponents
of vertex constants. Values 0, 1 and 2 have codes 0x40000000, 0 and 0x00800000.
D3D constant c0 starts after eight vectors in the buffer referenced by context
field +0x1E8C. At 0x86735 one variant has a minimum length of 68 plus six vectors
for each slot through the last occupied one. The first light record starts at
vector 67 of the block referenced by +0xE68. Code at 0x86756–0x8675F builds the
header `0x09004400 | word_count`. The direct path sends the header and data through
routine 0x4D6B0, writing to MMIO +0x2810. Addresses refer to the local disassembly
of this version.

### AGP list

- Calibration (`c`). Words A = 0xFFC3E020 and B = 0xFFC3EC20 set 0x2818 to
  0x0003E020 and 0x0003EC20 respectively. A followed by sixteen B words produced
  B on readback. Prepending a palette burst header for 0x2CC0 to the same B words
  left A in place. This distinguishes commands from data.
- Length test (`x`). After 0x09004404 and four markers, the format was unchanged.
  After 0x09004410 and sixteen markers, it took the marker value. Swapping A and B
  reproduced the result.
- Decisive test (`v`). We sent the format, 0x09004404, 1.5, 0.25, 1, color
  0xFF123456 and two copies of C = 0xFFC3F020 in sequence. We sent each list twice
  because 0x2A00 still showed the previous X after a single trial.

| Input format | 0x2818 after test | 0x2A00 | 0x2A0C and 0x2A10 |
| --- | --- | --- | --- |
| A without UV | 0x0003F020 (C) | 0x36000000 | previous UV |
| B with UV | 0x0003EC20 (B) | 0x36000000 | both 0xFFC3F020 |

In both cases 0x2A04, 0x2A08, 0x2A1C and 0x2A20 contained exactly Y, Z, RHW and
color. Replacing the header with 2 or 0 yielded 2 or 0 respectively in 0x2A00.
**The 9910 interprets the header as the vertex X coordinate.** The 9910 format
determines the number of words fetched. This explains the apparent success of
the four-word trial and rules out using the XP4 packet directly on this list.

### Port 0x2810

In trial `p`, sending B followed by a short XP4 packet changed neither format nor
visible engine state. Trial `m` sent an identity matrix, X scaling by 2 and identity
again, first from vector 0 and then from 8 with eight zero vectors before the matrix.
After each change we submitted the same screen vertex via a 9910 list. X always
read back as 2. A control with X = 4 yielded 4.

This tests the effect of constants alone on the existing XYZRHW path. We lack
confirmation of port reception, a vertex program and an object-space data mode.
Readback may precede any transform. The result leaves open a separate unit or
another activation method. Lighting remains untested.

### Repeating the test on an idle Tecra

The GPU may hang. Close 3D programs and save your work. After a successful run the
program restores the format it read but leaves texture palette entries and vertex
slots changed. The original driver reloads the palette when using a paletted texture.
Every mode starts with calibration. Example for the format and UV trial follows.

```sh
make -C tools/tecra/bench build/tlprobe.exe
python3 -I tools/tecra/tecractl.py put tools/tecra/bench/build/tlprobe.exe 'C:\TRIDTEST\TLPROBE.EXE'
python3 -I tools/tecra/tecractl.py run 'C:\TRIDTEST\TLPROBE.EXE' 'C:\TRIDTEST\TLV.TXT' v
python3 -I tools/tecra/tecractl.py get 'C:\TRIDTEST\TLV.TXT' work/tl/probe-v.txt
```

## GEOPROBE on 9910 rev. 63

The [program](../tools/tecra/bench/geoprobe.c) ran on Win98 SE with HAL 6046 new.
DirectDraw allocates an RGB565 target in local memory. After checking the format and
locking the surface, the test sends its own AGP list. The record buffer is 64 KiB
from the beginning of the borrowed list buffer. After each trial we read 4096 pixels,
the format and selected words in 0x2A00–0x2AA0. The third group has a different
field layout. We judge the result primarily by the image.

**Control.** Green triangle (8,8), (48,8), (8,48) on background 0x1234.
A pixel lies inside when x ≥ 8, y ≥ 8 and x+y < 56. After the CPU doubles X, the
control uses x ≥ 16, y ≥ 8 and x+2y < 112 in the same 64×64 window.
Both GPU images agree with CPU calculations pixel for pixel.

| Run | Pixels written | Differences from the standard triangle |
| --- | ---: | ---: |
| XYZRHW and color | 820 | 0 |
| CPU multiplies X by 2 | 1368 | 1132 |
| XP4 port, identity matrix or X multiplied by 2 | 820 | 0 |
| XP4 port, X multiplied by 2, without bit 22 or without RHW | 820 | 0 |
| RHW = 0.5 or 2, also RHW = −1 for one vertex | 820 | 0 |
| Z = −1 or 2 for one vertex, Z test disabled | 820 | 0 |
| XYZ and color, RHW omitted | 820 | 0 |
| XYZ without color, or bit 16 or 17 removed with the corresponding word | 0 | 820 |

We repeated the matrix trials from vectors 0 and 8 as in TLPROBE. This rules
out missing a position change visible only after rasterization in the tested mode.
The lack of effect from Z and RHW changes fits screen coordinates. We found no
homogeneous coordinate mode. In format 0xFFC3F020 the three numbers after XYZ
land in RHW, diffuse and specular. Trials (1,0,1) and (1,0,−1) do not establish
a normal format. We found no way to set a light.

When building the 7FDx mapping, HAL 6046 uses bit 17 for field 0 and bit 16 for
field 1 (probably X and Y). A blank image after removing them does not establish
their meaning. Clearing format bit 22 left this scene unchanged. An early version
of the test produced 49 extra pixels after an incomplete record. Moving target
clearing after the sequence of synchronizing format words removed the effect.
We do not attribute it to bit 22.

Median times over three measurements of a 64-triangle list were 224.54 µs for
the normal format, 224.27 µs without bit 22 and 224.75 µs without RHW. One control
took 397.48 µs. The measurement includes rasterization and list startup. It does
not isolate geometry cost from fill.

### Limits of 7FDx fetch

The 20 B record used 0x7FD02C0B, the AGP address in 7FD1/2, mapping 0x43210 in
7FD3/4 and 0x7FD50000. The 32 B variant also included the full mapping 0x76543210.
We tried indices 0,1,2, repeating the triangle, both command and format orders,
and prepending 0xFF800000. None produced an image. Some trials returned 0x7FD50000
as X and successive list words as Y and Z. The engine failed to decode the packet
in this state. The VertexBufEnable report in docs/05 has no captured list proving
hardware fetch. To find the missing condition we need the original driver's actual
list and initial state during a successful draw from a buffer. Until then, trials
changing the format via 7FDx remain inconclusive.

### Other driver evidence

In the eight XP, XP Ai1 and XP2 HALs examined, the 7FB family contains literals
0x7FB04330 (burst to 0x2CC0) and 0x7FB00354 (base for 0x2D50). No distinct matrix
destination is visible. This method misses encodings calculated entirely at runtime.
At reset, 6046, 6077 and XP2 from CAB 6186057 agree on 0x2F40–0x2F50 values
(1, 0x830097, 0x87009F, 0xBF0003, 0xF00B6C1B). We identified no candidate T&L
enable bit. GEOPROBE does not write these registers.

### Reproducing the tests

Use only an idle Tecra with a 565 desktop. Save work first. An early version once
exceeded the 200 ms timeout after a failed 7FDx attempt and took 8.3 s to return.
The next control passed. The program restores the original format after list
completion. The next engine user must initialize the rest of the 3D state,
including the target address. The test leaves HAL configuration unchanged.

```sh
make -C tools/tecra/bench build/geoprobe.exe
python3 -I tools/tecra/tecractl.py put tools/tecra/bench/build/geoprobe.exe 'C:\TRIDTEST\GEOPROBE.EXE'
python3 -I tools/tecra/tecractl.py run 'C:\TRIDTEST\GEOPROBE.EXE' 'C:\TRIDTEST\GEOM.TXT' m
python3 -I tools/tecra/tecractl.py get 'C:\TRIDTEST\GEOM.TXT' work/tl/geo-m.txt
```

Modes are control `c`, format `i`, geometry and timing `t`, matrices `m`, fetch `a`,
variants `d`, leading NOP `n` and full record `g`. Modes `f` and `w` require a valid
image from `a` in the same run. Exit code 10 means a stall, 11 a control or fetch
mismatch and 12 loss of synchronization. Code 0 means completion and successful
controls, without any verdict on T&L.

## When to revisit enabling hardware support

Identifying even one operation delegated to the GPU is sufficient. Look separately
for matrix and object-space position transfers and for light parameters and normals.
A narrower function is also possible, as described in [document 17](17-tnl-driver-and-vbios.md).
A future test should change only the matrix, then only the light direction, keeping
the same input buffer. Compare the image with a CPU reference and inspect the
command list to rule out driver-side vertex transformation. Simply enabling the
HAL flag would route unsupported commands to it. Vertex fetch packets 0x7FD0–0x7FD5
may reduce the cost of transferring transformed geometry but do not prove T&L.
