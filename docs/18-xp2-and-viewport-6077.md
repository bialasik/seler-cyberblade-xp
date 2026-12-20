# XP2 and viewport-transform trace in HAL 6077 (16.12.2026)

**Most important comparison result concerns 9910.** In Win98 driver 6.50.6077 I found a path that places six floating-point values derived from viewport and depth range into command list. This package variant does not appear in compared Toshiba 6046 emitters or two XP2 HALs. Earlier GEOPROBE from [document 12](12-tnl.md) did not include this packet.

This is a trace of **sending parameters** for one final geometry operation. Unknown whether 9910 rev. 63 uses them, whether unit accepts homogeneous coordinates, or whether it divides by W. No world, view, or projection matrix or light-source data was found here. Conclusions come from static analysis. Drivers and BIOS were not run.

**Supplement 17.12.2026, 6077 only.** In examined HAL path, clipping rectangle can change without resending coefficients. Active format still predicts RHW even when XYZ record has color in its place. Strongest clue leads to vertex fetch and descriptor validity. Details in sections 1 and 2.

[XP4 analysis in document 19](19-xp4-tnl.md) points to direct analogy with six fields B6h–BBh. In XP4, transition between XYZ and XYZRHW refreshes these fields separately from program and constants. In 6077, equivalent switch remains unidentified.

## 1. Six coefficients in 6077

File `work/tecra/bak6077/TRID9910.DLL`, SHA-256 `be7d5c0c4001ecbed172bcf620ee9fe32f2b75b79f0f7579c0d763a86bfac2f2`. Instruction addresses below are VAs in this release. Plus offsets refer to D3D context unless another structure is stated.

- DP2 #28, [VIEWPORTINFO](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2viewportinfo), goes through B010784E to B00C7C50. Procedure preserves X, Y, width, and height at +9D0…+9DC. x87 calculates halves and center.
- [ZRANGE](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2zrange) can be identified by number 32 (20h) and two values from state block at B00C72CE–B00C72E5. During state replay, B00C75F5 and B00C7718 call B00C7D00. This function stores minimum and maximum at +9E0 and +9E4 and computes difference. In main DP2 table at file offset 57158h, code 32 has default index 26h. No basis to assume Z is updated each run, especially without state-block replay.

| Order | Field | Value | Read in triangle emitter |
| ---: | --- | --- | --- |
| 1 | +9E8 | width / 2 | B010D683 |
| 2 | +9EC | height / 2 | B010D6CC |
| 3 | +9F0 | Zmax − Zmin | B010D6F5 |
| 4 | +9F4 | X + width / 2 | B010D71F |
| 5 | +9F8 | Y + height / 2 | B010D746 |
| 6 | +9FC | Zmin | B010D76B |

For viewport (0,0,1024,768) and depth range 0…1, these formulas produce **512, 384, 1, 512, 384, 0**. This is a calculation example. Both half-dimensions are positive. Code does not reveal where Y sign might change. Same values could also reconstruct clipping bounds. VIEWPORTINFO interface itself anticipates use in clipping.

### What emitter actually receives after context creation

B00BFBEC–B00BFC31 allocates and zeros A00h bytes, including final +9D0…+9FC. B00C029D–B00C02C5 copies target dimensions to rectangle fields +764 and +768. Among direct writes to +9F0 and +9FC, I found only B00C7D1D and B00C7D23. Both are in depth-range replay procedure.

In dispatcher B0102C09–B0102C1F, command number minus one selects byte from B0107D58, which selects address from B0107CBC. Commands 32–37, including depth range, material, lights, and transform, go to common indirect call B0107C22–B0107C2E. Command 39 instead goes through B010767E and B01076C8 to state-block replay.

[Document 20, section 5](20-7fd5-and-vertex-buffer-6077.md) identifies the indirect call as D3dParseUnknownCommand in Direct3D runtime. Open question is who and when fills the Z-range block.

| State at full-descriptor emission | Six values for (0, 0, 1024, 768) | DWORD pair for Z scale |
| --- | --- | --- |
| VIEWPORTINFO only after context zeroed | 512, 384, **0**, 512, 384, 0 | 7FD60000h, 7FD60000h |
| Also replayed Z range from 0 to 1 | 512, 384, **1**, 512, 384, 0 | 7FD60000h, 7FD63F80h |

These are two conditional calculations. In first case, unconditional `Z' = Z × scale + translation` would map all finite Z to zero. For depth-mapping hypothesis to be consistent, additional initialization, another operating mode, or special meaning of zero must be shown. Sending six values alone is not enough to determine hardware function.

### Clipping rectangle and W information

- **DP2 28.** B010784E calculates coefficients from original dimensions. Only later, B010787A–B01078ED limits right and bottom edges to target size or bounds from +7D0 and +7D4. It packs vertical into +764, horizontal into +768. B01078F3–B0107910 sets 800h in +3C and +40 and 1 in +448. During drawing, B00ECE72–B00ECEAF sends 7F9C8321h with these two fields. Direct variant B00EB990–B00EB9BE writes them to [2C80h and 2C84h](08-3d-registers.md). Rasterizer has a separate boundary descriptor.
- **DP2 29 (WINFO).** B010791B–B010796B compares two values. For equal finite values it sets 10h in +708; for different values it clears that bit. B00ECB8E–B00ECBB7 sends +708 through 7F88302Fh, while B00EB49B–B00EB4A1 writes it to 2C08h, fog state. Command 29 alone does not force this register emission. This branch shows no passing of both W values to 7FD6 or position division by W.

## 2. How these fields reach the list

Traced path concerns full triangles. Code condition is met only in a particular configuration.

1. Pointer at B0124E64 leads to name `VertexBufEnable`. B00B4DF1–B00B4E38 clears bit 3 in field +583 of global structure and sets it after reading character “1”. This is a driver setting; corresponding hardware bit is unidentified.
2. In branch B0102AFB–B0102B58, for +810 ≤ 3, an outside-user-DP2 buffer, mentioned bit, and nonzero buffer-descriptor pointer are required. Then B01251AC gets 1 and +634 points to descriptor. Second path to setting this state is at B0109E4D–B0109E76.
3. For +65C=3, B01046F0–B010471C also checks B012516C and B01251AC. If both are nonzero it calls B010D3D0; alternative is B010A320. This is a real reference from draw code. It is not known whether Tecra met these conditions.
4. B010D3EC and B010D603 check mask 01000000h in +3C. If set, B010D60B–B010D7A4 emits buffer descriptor and coefficients, then clears bit. If clear, emitter skips entire descriptor. At end it writes triangle command, format, three DWORD indices per triangle, and 7FD04210h (B010D7AE–B010D831).

### When field map is complete

On entry to DP2 with +810 ≤ 3, parser B0102B15 calculates stride and offsets. B00C7AF1 checks **previous** B01251AC value. Only if nonzero does B00C7B06–B00C7B98 build map of positions, colors, and UV in +62C…+630. Only later B0102B40–B0102B52 selects fetch from current buffer.

This does not prevent header emission. B0102B58–B0102B7A sets bits 1Bh in +44 and 1 in +448. Before first triangle list, B0104653–B0104670 can enter B00EC970. With nonzero +44, function calls B00C1C20 and clears +44. B00C1C20–B00C1C93 then checks **current** B01251AC. If fetch is active, it refreshes only UV in map (+62F and +630) and sets 01000000h in +3C. Thus a 7FD6 descriptor can be emitted even if after transition from 0 to 1, position and color retained old indices. If +62C…+62E are still zero, each such component points to first vertex word.

**Reverse ordering also exists in same HAL.** DP2 #49 (B0107994) sets stream source through B0109D80. For stream 0 with valid descriptor, B0109E4D–B0109E76 may enable fetch. DP2 #47 (B0107974), for nonzero even format value, invokes parser through B0109D52–B0109D71. During replay of both states B00C764A precedes B00C7676; in second variant B00C7756 precedes B00C7777. Parser can then build complete map for current buffer. DP2 #52 for triangle list goes through B0107AEA, B0109F50, B0109FC0, and B010A125 to B0110980. There B0110A4B calls same emitter B010D3D0.

### What changes between two draws

Consider two separate TRIANGLELIST commands (DP2 #18) in one DP2 call, one triangle each. Assume one pass, no textures, active buffer, no list switch, no other state change. In this branch B00C20B0–B00C211D sets pass step +6F4 to 3. After drawing, B0104721–B0104743 and B00C2130 finish passes. Return through B01065B6 and B0107C40–B0107C4C leads to B0102BA1, after +44 initialization.

| Event | Visible code effect |
| --- | --- |
| First triangle, 01000000h set in +3C | Address, map, and 7FD6 emitted. B010D79E–B010D7A4 clears bit. |
| Between triangles, VIEWPORTINFO only | Context values and 800h state change. With +44=0, rectangle update skips B00C1C20. |
| Second triangle, bit remains clear | Jump B010D605 → B010D7A9 skips whole descriptor. Command, format, indices 0, 1, 2, and 7FD04210h remain. |

**Address matters too.** B01046C9–B01046EC calculates data start from `wVStart × stride`. B010D60B–B010D670 uses it only in full descriptor, in 7FD1 and 7FD2. B010D808–B010D82D starts indices at zero on each call. For starts 0 and 3 at 20 B stride, second call calculates 60 B offset, but with bit clear does not encode it in address or indices. This also applies to pair without VIEWPORTINFO.

Stronger example is two start sequences **(0, 3) and (0, 9)**. Under same conditions, second packet is identical though requested offsets are 60 and 180 B. Even automatic base adjustment by chip would not distinguish these sequences from packets. It remains open whether runtime supplies both sequences in one batch and whether bit remains clear in practice. Separate DP2 call sets +44 again.

### Do other emitters compensate for address change

In all 14 procedures with 7FD50200h, address argument is read inside 01000000h branch. When skipped, none adds argument to indices. They differ in index source.

| Index source when descriptor is skipped | 6077 procedure starts |
| --- | --- |
| Counter or sequence beginning at zero | B010B670, B010BA70, B010C2C0, B010D3D0, B010E170, B010EB50 |
| Input index array | B010BE90, B010C6E0, B010D850, B010DCE0, B010E650, B010F040 |
| Three indices passed separately | B010CB30, B010CF70 |

Difference is visible already at caller. DP2 #3 passes constant base to B010D850 (B0104BBF–B0104BC7). Changing indices alone is enough. DP2 #26 at B010509D–B01050E6 adds start × stride to base, and B010DCE0 uses result only after B010DF15. B010E118–B010E14F widens three 16-bit indices to DWORD without adding start. Here changing base with identical indices can again disappear.

**Project conclusion.** If buffer fetch is confirmed, keep base fixed and add batch start to indices as written, provided result fits supported range and buffer. If range is exceeded, move base and refresh descriptor. Full descriptor is 18 DWORDs, or 72 B. That much list data can be saved on a start-only change versus resending descriptor. Index count stays same. This is list-size arithmetic, not a time measurement.

Stride is a separate condition. For DP2 #52, B0109F5D–B0109F63 multiplies start by size derived from FVF (+860). B0109FC6–B0109FE4 allows a larger declared stream stride (+820), also used to calculate record count. With 20 B size, 24 B stride, and start 3, this gives 60 B instead of 72 B before entering emitter. Custom code should calculate address from actual stride and use FVF for field layout.

### Does XYZ change position interpretation

Parser B00C799B–B00C79CE rejects format with normal (10h). For XYZ it starts with 12 B; for XYZRHW, 16 B. B00C79F2–B00C7A02 saves diffuse-color offset at +830. During map build, first four indices come from constant 3210h and color index from offset divided by 4.

From initialization at B00C0253, +6F8 mask contains 34000h (X, Y, RHW). I found no direct clearing of bit 4000h in writes to this field. Untextured branch B00C20C9–B00C20DB explicitly sets it. B010D409–B010D4DE reads successive indices from this mask. Values below are calculated for complete map, Z and diffuse active, no specular or UV. This reconstructs encoding without assuming runtime actually passes both formats.

| FVF | Stride | X, Y, Z, RHW, diffuse indices | 7FD0 | 7FD3 | 7FD4 |
| --- | ---: | --- | --- | --- | --- |
| 044h, XYZRHW + diffuse | 20 B | 0, 1, 2, 3, 4 | 7FD02C0Bh | 7FD33210h | 7FD40004h |
| 042h, XYZ + diffuse | 16 B | 0, 1, 2, **3, 3** | 7FD0240Bh | 7FD33210h | 7FD40003h |

In both cases full descriptor ends same way, with 7FD50200h and six coefficients. **In second record, color occupies RHW slot.** Choosing XYZ does not switch emitter to separate transform path.

### How CPU treats same geometry

Alternative B010471C → B010A320 with list active sends format from +6F8 with mask FF800020h. For culling modes 2 and 3, B010A439–B010A49A calculates triangle orientation from input X and Y. B010A32E selects procedure from table B0126508 according to +38. TEXTUREPERSPECTIVE state switches bit 10h of this index while keeping RHW in output mask (B00C53CE–B00C5420).

| Index and procedure | First-vertex position | RHW | Diffuse |
| --- | --- | --- | --- |
| 05h, B00C89B0 | X and Y reduced by about 0.0005, copy of Z | 1.0 | from +830 |
| 15h, B00D28E0 | same | word at +0Ch in record | from +830 |

Visible at B00C89DE–B00C8A37 and B00D290E–B00D2966. Constant B01251B4 initially is 3A03126Fh. Both variants fit screen-space coordinates. In second, even for XYZ + diffuse on CPU, read at +0Ch overlaps color. Neither variant maps X and Y by viewport half-dimensions.

### What makes 6077 packet different

After 7FD0–7FD4, driver builds end of map with base `0x7FD50200`. Then writes **12 DWORDs with 7FD6h prefix**, two per float32 from table. Low 16 bits go first, then high. For example, 512.0 is 44000000h, so result is 7FD60000h and 7FD64400h. Write order into buffer at B010D6C4–B010D6C9 settles this because instructions prepare some values earlier. Meaning of 0200h mask in 7FD5 is unknown. Extra data is 48 B on descriptor refresh.

| HAL | Sites with 7FD50000 base | With 7FD50200 | 7FD60000 literals |
| --- | ---: | ---: | ---: |
| 9910 Win98 6046 | 14 | 0 | 0 |
| 9910 Win98 6077 | 0 | 14 | 168 |
| 9910 NT 1047034 and 1879556 | 13 each | 0 | 0 |
| 8820 NT 4286389 and 4286756 | 13 each | 0 | 0 |
| 9960 NT 6186057 and 6186108 | 13 each | 0 | 0 |

Counts are DLL literal counts, not calls. Single byte sequence in control-panel library does not show emission. In 6077, 168 is 14 repeats of 12 words. This explains why earlier 7F88 and 7FB write comparison showed no difference.

In 6046 at B00FABE1–B00FABFF and XP2 6186057 at 54D96–54DDE, triangle command and format follow short 7FD5. In XP2 6186108 corresponding constants are at 5849E and 58595–585AB. Earlier GEOPROBE tested both orders of command and format with short header. Lack of 7FD6 cannot explain that failure, since 6046 also omits it. **I do not recommend enabling VertexBufEnable.** [Earlier tests](05-testing-on-the-tecra.md) stalled.

## 3. What XP2 also explains

Both 9960 packages are Toshiba variant. In 6186057, `t996022is.inf` points to `DEV_9960&SUBSYS_00011179`. Addresses below refer to `tridxp.dll` 6.5103. Package links are in [table in document 12](12-tnl.md).

- 17672–176D9 groups 9910, 8820, and 9960 for some flags, but fills +26C differently for 9910 and 9960. At 18BB7–18BF6 all three receive same value in C0878. This is a multi-chip driver; code being present in 9960 package does not prove it is active only on XP2.
- 70428–70433 emits 2F50h with value F00B6C1Bh known from XP reset. 6E3A7–6E3AC makes this write directly. 820DE–820E9 clears 2368h, while 616C3 and 616D5 set A0001h or A0000h. This is known [list control area](03-win98-driver-analysis.md).
- 71229–71235 sends 1 to 2DC4h. Direct version 6F5E1 writes 1 immediately after address loop, before calculating positions in 2DB0, 2D98, and 2D80. Same arrangement appears in 6186108 at 72A2D and 7495E. This is a texture-update clue. Exact register function is not established.
- Additional addresses 2100, 212C, 2144, 2148, 214C, 2180, and 2184 lie in 2D area. None identifies a matrix port.

## 4. XP2 platform BIOS. Unexpected 8820 identifier

[Satellite A25-S207 specification](https://www.manualslib.com/manual/329085/Toshiba-Satellite-A25-S207.html) lists M1672 and CyberBlade XP2 with shared memory. This matches [CyberALADDiN-P4 description](http://www.yjfy.com/A/ALI/mainboardchipset/cyberaladdin-p4.htm). I unpacked two Toshiba Satellite A20/A25 packages.

| System BIOS | COM file | Unpacked size | VBIOS starts at |
| --- | --- | ---: | ---: |
| [1.20](https://web.archive.org/web/20150702154613id_/http://cdgenp01.csd.toshiba.com/content/support/downloads/1a20v12.exe) | biofcf8t.com | 5A000h | 40000h |
| [1.40](https://web.archive.org/web/20150701011118id_/http://cdgenp01.csd.toshiba.com/content/support/downloads/1a20v14.exe) | biofcf8t.com | 5B000h | 41000h |

Both VBIOS copies are identical. They are 49152 B, have valid modulo-256 checksum, date 04/29/2003, and string TOSHIBA Video BIOS V1.10. SHA-256 `d30eba423dd77f93f6a55326e08800b9685997808f7adb77fc5987780595c467`.

**Three independent identifiers in image.**

1. PCIR structure at +34h contains 1023:8820. String at +80h says CYBER 8820.
2. Procedure +26F6–2702 searches for PCI device through INT 1Ah with DX=1023h, CX=8820h. This confirms number is used in code.
3. System 1.40 device table lists 10B9:1672 at 397D1h and 1023:8820 at 39873h. In 1.20 these are at 38799h and 3883Bh respectively.

POST entry +0003 → +004C → +6EE8. Call +6F4E leads to +2617. Loops +2663 and +2690 read 10 pairs from +2765 and 26 pairs from +2731. As on [Tecra](17-tnl-driver-and-vbios.md), these are sequencer and CRTC registers. Apparent 2F50h literal at +273A crosses pair boundary CR2C=50h and CR2F=00h. ROM has no literals 7FD0h–7FD6h, 7F88h, or 09004400h. No T&L-unit configuration was found.

These two versions document an **integrated M1672 platform**. No separate ROM with PCIR 1023:9960 was obtained. Candidate for further search is [DynaBook Satellite 1860](https://dynabook.com/pc/catalog/satellit/03020718/spec.htm) with Intel 845MP and separate CyberBLADE XP2. ID must be confirmed from image itself. Commercial name does not settle GPU revision.

To repeat extraction use [local extractor](../tools/tecra_vbios.py). It uses SHA-256 of COM and ROM. Each package needs separate directory because of shared COM filename. Example with previously downloaded archive in `work/tl/bios/`:

```sh
unzip -n work/tl/bios/1a20v14.exe biofcf8t.com readme.txt -d work/tl/bios/1a20v14
python3 -I tools/tecra_vbios.py work/tl/bios/1a20v14/biofcf8t.com work/tl/bios/1a20v14/satellite.rom
```

## 5. Vendor documentation and next step

No TRM or SPG for XP, XP2, or Blade XP/T64 was found. Search covered English and Chinese names, datasheet indices, links to old drivers and CD/FTP materials, and [Trident–XGI contract exhibits](https://contracts.justia.com/companies/trident-microsystems-inc-38452/contract/887617/). No manual filename or complete OEM-material index was found.

In **6077** itself, two questions remain open. Who initializes Z scale before first draw, and what determines whether chip uses coefficients? For custom driver, track address validity, field map, and viewport parameters separately, even if hardware requires sending them together. CPU savings from direct vertex fetching remain a hypothesis. No basis to advertise hardware T&L.
