# CyberBlade XP 9910: bit 0200h in 7FD5 and vertex fetching (17.12.2026)

**HAL 6077 sets bit 9 in every one of its 14 7FD5 emission sites.** Changing XYZ to XYZRHW does not switch this bit. Two standard Direct3D formats can be selected for which the entire 72 B descriptor is identical. In [XP4](19-xp4-tnl.md), this position-class change has a separate representation in driver state and affects coefficient selection. I also identified the recipient of matrix and light commands. Main DP2 loop in 6077 passes them to Direct3D function handling unrecognized commands (section 5).

Static analysis of local Win98 6.50.6077 release. VA and D3D context fields as in [document 18](18-xp2-and-viewport-6077.md). Other module is 16-bit TRID9910.DRV, SHA-256 `e9863707d1223ffb07a8602e73cfaf2b212d0703356df0af8f541725559515b8`. I used Ghidra exports, x86 disassembly, and MinGW-w64 headers `d3dtypes.h`, `ddraw.h`, `ddrawi.h`. Driver was not run and no card trials performed.

## 1. Which 7FD5 bits actually change

All 14 procedures mentioned in section 2 of document 18 repeat eight conditions on +6F8. Each active component takes 4 bits and gives source DWORD number in record, zero-based. Inactive components use no map entries.

| Mask in +6F8, in order | Components | Source-number fields |
| --- | --- | --- |
| 20000h, 10000h, 8000h, 4000h | X, Y, Z, RHW | +62C, +62D |
| 2000h, 1000h | diffuse, specular | +62E |
| 0C00h, 0300h | U0 and V0, U1 and V1 | +62F, +630. Each nonzero group enables a pair |

In B010D3D0, EDI starts at zero (B010D3EA). First eight components fit in 7FD3 and 7FD4. Only for second UV pair does B010D566–B010D5DC separately check for eight entries for U and V. For ninth and tenth entries, shifts of 32 and 36 on 32-bit x86 register yield 0 and 4. Thus only V1 or both U1 and V1 can reach EDI. B010D6B2–B010D6C4 ORs in constant 7FD50200h and writes result.

| Low-word bits of 7FD5 | 6077 behavior |
| --- | --- |
| 3…0, 7…4 | Source indices for components 9 and 10. Unused fields are zero |
| 8 | Always 0 |
| 9 | Always 1, regardless of component count, stride, or FVF |
| 15…10 | Always 0 |

Examples computed from code for full map, all listed fields active, and successive UV sets. In every row first eight entries yield 7FD33210h and 7FD47654h. For these strides, B010D5E8–B010D650 assembles header as `7FD00001h | (stride_in_bytes << 9) | 400h | (field_count << 1)`.

| FVF | Stride | Field count | 7FD0 | 7FD5 |
| --- | ---: | ---: | --- | --- |
| 1C4h, XYZRHW, both colors, TEX1 | 32 B | 8 | 7FD04411h | 7FD50200h |
| 244h, XYZRHW, diffuse, TEX2 | 36 B | 9 | 7FD04C13h | 7FD50208h |
| 2C4h, XYZRHW, both colors, TEX2 | 40 B | 10 | 7FD05415h | 7FD50298h |

**Important dependency for OpenGL.** Same FVF may produce a different map. B00C1C20–B00C1C93 selects offsets from table +838 according to indices +4C0 and +534. When B01251AC is active, it updates +62F and +630 and sets 01000000h in +3C. B00C2D80–B00C2DDB works similarly. If both stages select UV0 in 1C4h record and mask enables both pairs, result is 7FD50276h at 32 B stride. This implies possibility of repeating coordinates without copying them in record. When caching descriptor, account for UV selection by each stage and field mask. Support for such fetch on 9910 rev. 63h remains unconfirmed.

After 7FD5, every full emission has 12 words of 7FD6, two halves of each six float32 values from +9E8…+9FC. Co-occurrence of 0200h with this extension fits extension-marker hypothesis. No variant changing only this bit exists, so it cannot be distinguished from permanently set mode or reserved field.

## 2. Two distinct position types, identical descriptor

In classic Direct3D definitions, both records are 32 B, with diffuse at byte 16, specular at 20, and UV at 24.

| Format | DWORD 0–2 | DWORD 3 | How parser reaches byte 16 before color |
| --- | --- | --- | --- |
| D3DFVF_LVERTEX, 1E2h | XYZ | reserved field | 12 B + 4 B for bit 20h |
| D3DFVF_TLVERTEX, 1C4h | screen-space XYZ | RHW | 16 B for XYZRHW |

B00C798A–B00C79EC saves original FVF at +864 and, for bit 20h, offset of extra field at +86C. B00C7B06 starts map at 3210h in both cases. Index 3 therefore lands at RHW position regardless of fourth DWORD meaning. B00C7B58–B00C7B92 obtains UV offsets from B0124990 and B0124994, so texture state also matters.

With B01251AC active already while building map, UV0 at byte 24, mask 3FC00h, same start address and same coefficients, full emission by B010D3D0 yields same first table row from section 1 in both cases, identical 7FD1/2, and all 12 words of 7FD6. This compares descriptors. Vertex data can differ. Unknown whether runtime passes both formats here without earlier processing.

- Read of +864 at B010FD82–B010FDA9 checks 20h when expanding point. Second FVF copy in +5F8 serves, among other things, state blocks and determining UV set count. In traced triangle path there is no equivalent to XP4 choice between 59B20 and 5A330 based on position class.
- D3DFVF_VERTEX (112h) contains normal. B00C79C0 rejects it with result 80070057h. When FVF is set directly through DP2 #47, result returns through B0109D71 to B0107980. Older path B0102B15 ignores result. Parser has already zeroed +830…+86F and set stride to 12 B, so continued execution on that path does not indicate normal support.

## 3. When DirectDraw publishes a buffer at all

P is base from pointer B0124C08; G is base from B0124BB4 (DRV offset 67F6h). B00B23AD–B00B23E8 in DLL fills table P+430 with mask 1Fh and five buffer-handling functions. **VertexBufEnable=1 alone is not enough to publish this table.**

In DRV, 1008:C71D–C73C writes pointer to `lpDDExeBufCallbacks`, and 1008:C7B9–C7CC advertises `DDSCAPS_EXECUTEBUFFER`. Both locations require both conditions:

1. P+583 has 08h, i.e. VertexBufEnable read result.
2. 04h is clear in word 6850h, i.e. 40000h is clear in DWORD G+58.

DLL sets this second mask, among other cases, when 8000h is absent from G+64 (B00B2434–B00B2448) or opening device or DeviceIoControl 8002h fails (B00B2662–B00B26B4). Bit 08h in P+583 may remain set. G+58 also affects list-use decision at B00B2515–B00B2533. These conditions concern AGP-path availability.

## 4. Source of address and size

- B00B345A–B00B3487 requires `DDSCAPS2_VERTEXBUFFER` or `DDSCAPS_EXECUTEBUFFER`, and both `WRITEONLY` and `VIDEOMEMORY`. If not, B00B35CA–B00B35F2 selects RAM and zeros descriptor pointer at +24 in global surface structure.
- On AGP path, B00B3497 looks for heap with 08h flag. B00B34EC–B00B352C calculates N as integer division of buffer size by FVF stride from B00C7BB0. It passes width 120 × N and height 1 to HeapVidMemAllocAligned. B00B3560–B00B35BE builds three 24h-byte descriptors linked in a cycle. Segment starts divide returned length by three, rounded down.
- Nominal 40 B per vertex in each segment corresponds to ten map DWORDs. Actual 7FD0 stride still comes from +860. Lock (B00B36DE) returns pointer from surface +14; Unlock (B00B36FE) reports success. No conversion to 40 B or segment rotation is visible there.

In B00BD070–B00BD08B, for heap number i, driver writes `fpGARTDev` to `P + 4C4h + 4 × i` and `fpGARTLin` to `P + 4D8h + 4 × i`. Field order comes from [DD_UPDATENONLOCALHEAPDATA](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/ns-ddrawint-dd_updatenonlocalheapdata). B00B3544–B00B355D copies them into first two descriptor DWORDs. For triangle lists, B0102ADB–B0102AE9, B01046C9–B01046EC, and B010D60B–B010D670 yield in bytes:

`address_7FD1_2 = fpGARTDev + (linear_buffer_start − fpGARTLin) + DP2_offset + wVStart × stride`.

[GEOPROBE](../tools/tecra/bench/geoprobe.c) uses `g_agp + VB` for borrowed list buffer from [agplist.h](../tools/tecra/bench/agplist.h). Formulas agree if this buffer address pair has same difference as heap base pair and VB covers entire offset. No basis to attribute earlier blank image to address error. Trial used short descriptor 7FD50000h without 7FD6.

## 5. Where matrices and lights go

**Indirect call at B0107C2E leads to D3dParseUnknownCommand.** This is a function supplied by Direct3D runtime. Identification can be reconstructed without knowing function names in driver image.

1. At GetDriverInfo, B00BD50E–B00BD51E compares 16 bytes at B00B1380 (file offset 780h). Decoded GUID is `2e04ffa0-98e4-11d1-8ce1-00a0c90629a8`, exactly `GUID_D3DParseUnknownCommandCallback` from ddrawi.h. B00BD520–B00BD529 writes value from request +1C to G+DB. [DrawPrimitives2 documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/nc-d3dhal-lpd3dhal_drawprimitives2cb) confirms pointer direction and role of function.
2. At B0102C09–B0102C1F, DP2 number minus one selects byte in B0107D58, then that DWORD in B0107CBC. For IDs 32–37, index 26h and address B0107C22 result. This covers ZRANGE, SETMATERIAL, SETLIGHT, CREATELIGHT, and SETTRANSFORM. IDs 45, 46, and 48 also land there.
3. B0107C22–B0107C2E passes command address and resume-address location, then calls pointer from G+DB. On result 0 loop continues at returned address. On error, B0107C76–B0107C8E writes position and error code. In this branch HAL does not unpack matrices or light parameters into card commands.

Entry #47 is easy to overestimate. For ordinary setting outside state-block recording, B0109D52–B0109D7C ignores zero and handles with bit 0 set, returning success. Nonzero even value is passed to FVF parser. In [XP4](19-xp4-tnl.md), after position type is recognized, program selection and constant submission could be traced. That sequence is not visible in 6077. Separate path for replaying Z range from state block is described in document 18.

**Conclusion for 9910.** This narrows search to other state-supply paths, e.g. OpenGL ICD. Strongest evidence would be tracing matrix or light through to a list write or registers. HAL analysis does not settle physical presence of T&L in chip.

[OpenGL ICD comparison in document 21](21-xp4-vertex-program-and-xp.md) follows procedure selection in XP4 through GPU program code. In XP 6077, both traced emitter tables use screen-space position.
