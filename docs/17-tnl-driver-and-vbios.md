# CyberBlade XP and Blade XP: T&L traces in drivers and VBIOS (16.12.2026)

**For 1023:9910 in Tecra 8200, I would leave transformation and lighting on CPU.** Strongest new evidence is vertex handling. Toshiba HAL 6046 reserves 16 bytes for position and no space for normal. Seven later or related HALs explicitly reject a format with normal. Original OpenGL 6077 shows matrix multiplication and light calculations on x87. I found no recognizable T&L initialization in recovered Tecra VBIOS.

This is static analysis. [Document 12](12-tnl.md) contains earlier Tecra results, vendor statement sources, and links to all packages. No new hardware trials were run. Lack of control of a block in examined paths does not settle whether it physically exists in revision 63.

## 1. We have VBIOS for this exact model

[Archived Toshiba package 4820v16.exe](https://web.archive.org/web/20150626202259id_/http://cdgenp01.csd.toshiba.com/content/support/downloads/4820v16.exe) contains system update **1.60** dated April 9, 2002 for Tecra 8200. It includes separate **TOSHIBA Video BIOS V1.70**. We do not know whether physical Tecra has same version installed. Update image may also differ from copy in RAM after POST.

| Object | Size | SHA-256 |
| --- | ---: | --- |
| `4820v16.exe` | 781312 | `bf0f0d29ed6e2f225e48ee26cfe0678a3c5dcf03700e965f1c09922b5c2ec44c` |
| `biofc61t.com` | 254765 | `981946c8f2bd44a1eca055845884ab20a0b999237e78b75e3769681bd365a715` |
| Unpacked system image | 524288 | `0788dd163a60df7198f1644dc06bc08a20a0befcb17c7d746876e62331cf3a21` |
| `tecra.rom` | 49152 | `f9d186c218a3c223708ffdfa85c665cbcc8d22a6baa68c674370925715a86406` |

VGA ROM is in system image range `[0x40000, 0x4C000)`. Signature `55 AA`, size `0x60 × 512`, byte sum modulo 256 is 0. Pointer at +0x18 leads to `PCIR` at +0x34. ID `1023:9910`, class 030000, length again 0x60 blocks. Strings at +0x80 and +0xAA1C identify Trident CYBER 9910 and Toshiba version respectively. All BIOS offsets below are from start of these 48 KiB.

### What POST actually does

| ROM offset | Finding |
| --- | --- |
| 0003 → 004C → 67FC | 16-bit POST entry. Call from 684F leads to initialization at 25B7. |
| 25BD–25E4 | ROM byte +007B is 74h. It goes to GRB8; bits 7, 6, 4 form initial CR5D = 03h. Helpers 2373 and 2386 select graphics controller and CRTC respectively. |
| 262F–265A | Bit 4 read from GRB8 selects write set to GR99–GR9C. No link from this branch to geometry commands. |
| 26A4–26BB | Helper 22FB selects port 3C4h. Loop sends ten index/value pairs from +2840. Pair at +284A is SR7A = 00h. Toshiba README links this write to image corruption during AVI playback. |
| 26E0–26F9 | After CRTC selection, loop sends 20 pairs from table at +2818, including CRC1 = 40h. **2818h here is ROM data offset.** Only literal 18 28 in image is this loop argument. There is no MMIO +2818 write controlling vertex format. |
| 68EB–6911, 6948 | Install INT 10h vector at CS:010C. AH functions below 1Dh use table +00D2, AH=4Fh goes to 8EAE, others pass through INT 42h. |
| 8E82–8F03 | VBE dispatcher and 4F00h response. For query with VBE2 signature, version from table +8E6D is 0200h; otherwise 0102h. |

**Note three registers with index 5Dh.** [X.org driver](https://github.com/NetBSD/xsrc/blob/trunk/external/mit/xf86-video-trident/dist/src/trident_driver.c#L2666-L2696) checks **SR**5D through 3C4h on some desktop cards. POST above uses **CR**5D through 3D4h or 3B4h. Helper +2341 also selects **GR**5D through 3CEh. POST value 03h does not identify desktop variant.

### Search limits

I also checked little-endian literals across all 48 KiB. No words `2810`, `2A0C`, `2A10`, `2F40/44/48/4C/50`, `7F88`, `7FD0`–`7FD5`, or DWORDs `09004400`, `00830097`, `0087009F`, `00BF0003`, `F00B6C1B`. Last four are from driver initialization described in document 12. No matrix, normal, or light loading sequence was found. This method may miss addresses assembled across instructions, indirect writes, and system code outside ROM. VBIOS alone is enough to initialize display and may not initialize 3D engine at all. Its result therefore weighs less than HAL analysis.

### VBIOS 1.60 in Tecra versus VBIOS 1.70 in update (20.12.2026)

Tecra has system BIOS 1.50 and **VBIOS 1.60** dated 14.02.2001 (flash and C0000 dumps, `work/results/rom-2026-12-20b/`, byte-identical to overnight `work/results/rom37/`). System update 1.60 carries VBIOS 1.70 dated 09.10.2001 (`tecra.rom` above). Byte comparison with offset matching (certain):

- Only code change is extra `xor ah, 40h` instruction in 1.70 at +44BF, in branch setting bits 6–7 of Misc Output register (3C2h, horizontal and vertical sync polarity). It reverses horizontal sync polarity in this branch. Matches BIOS 1.60 change log: “some CRTs will not display when set to 1024x768 simultaneous display mode”.
- About 540 other differing locations are shifted 2-byte pointers and jumps (three bytes inserted, one padding byte removed), version/date string, and checksum bytes.
- Memory-clock tables (SR16/SR17) and CR1B–CR1D, frequency index (3, or 133 MHz), startup SR and CRTC tables (+2818, +2840), and mode tables are identical.

Conclusion: VBIOS 1.70 changes nothing affecting 2D or 3D performance. System BIOS 1.60 change log also lists nothing graphics-related other than that CRT case (AGP chipset register change was already introduced in BIOS 1.40; Tecra has 1.50).

## 2. Does desktop Blade XP open another path

In [package 1047034](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=20c59293-d24c-4408-9d6e-e863deed59b7), `trident.inf` and `t9910dti.inf` describe CyberBlade-XP and Blade-XP 6.4022-003LICD. Both point to `DEV_9910&SUBSYS_99101023` and same `tridxp.dll`, `tridxpm.sys`, and `tridicdf.dll`. This provides direct comparison of reference variants. Tecra subsystem is `00011179`. Shared driver does not guarantee same silicon revision, memory, or chip configuration.

- Desktop sets `DesktopProduct=1`, `InternalBus128=1`, `PowerSavingOff=1`. Mobile variant removes first and sets other two to 0.
- In NT miniport from package, read of `DesktopProduct` at VA 177B4 with value 1 leads to clearing bit 80h in structure field +B0. At 1D57C–1D5C3, value 0 for `InternalBus128` clears bits 40h and 20h in field +62C. Value 1 skips clearing. No basis to infer physical bus width or how T&L is enabled.
- PE `.biosdll` section in `tridxpm.sys` includes mode table from VA 3A780. Code 1D76F–1D7A9 reads records with 1Eh-byte stride. BIOS extension strings do not identify it as VGA ROM.

[ALi M1644 statement](https://device.report/m/eadba6cfbe469d681b85fd273015f84c45decef951489175e30bb471b4f61e2b.pdf#page=1) concerns bridge integration. [Trident report](https://www.sec.gov/Archives/edgar/data/859475/000089161802004457/f84573e10vk.htm) distinguishes these products. Result below for 8820 is especially relevant to integrated variant, although it does not cover every OEM release.

## 3. Direct3D from input format to fetch command

Addresses in this and OpenGL section are VAs in given file, not file offsets of tables from document 12. All address values are hexadecimal.

**Win98 6046.** In `trid9910.dll`, B00F2285–B00F22E8 starts record stride at 16 B. Diffuse and specular flags add 4 B each. Texture coordinates follow. Result goes to +3E0, FVF to +3E8. Code does not add 12 B for normal or switch base to 12 B for XYZ. For example, XYZRHW + diffuse + TEX1 is 28 B; XYZ + normal + TEX1 needs 32 B and by this calculation would get 24 B. This illustrates parser limitation. There is no explicit error for normal. Dispatcher B00F246E–B00F2484 limits its own DP2 table to codes 1–42.

**Newer HALs.** These locations route validation to `E_INVALIDARG` (80070057h) when `D3DFVF_NORMAL` bit (`0x10`) is set.

| PCI | Version or CAB | Bit check | Error branch |
| --- | --- | --- | --- |
| 9910 | 6077 Win98 | B00C79C0 | B00C7BA2 |
| 9910 | 1047034 | 573F1 | 57546 |
| 9910 | 1879556 | 58EB1 | 59006 |
| 8820 | 4286389 | 5A581 | 5A6D6 |
| 8820 | 4286756 | 5E271 | 5E3C6 |
| 9960 | 6186057 | 5E651 | 5E883 |
| 9960 | 6186108 | 62631 | 6284C |

**Why DP2 #47 looks promising.** In these seven tables `SETVERTEXSHADER` has its own handling. Codes 44–46 and 48, including program creation and constant setting, go to default path. [Microsoft says code 47 must be handled](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2vertexshader) even without programmable vertices. Then handle gives FVF of zero stream. This is what examined 1047034 path does.

1. Dispatcher 5D9C6–5D9DA uses tables 635A8 and 63514. Code 47 via index 19h leads to 62E8B. One DWORD there goes to 5D0F0.
2. Outside state-block recording, code 5D128–5D145 skips zero and odd values. It stores remaining value at +5F0 and marks change in +448.
3. At 5D98D, format from +5F0 goes to 573B0. After rejecting normals, code distinguishes XYZ and XYZRHW sizes (12 and 16 B), adds attributes, and writes stride at +85C. This explains XYZ handling. Stride 12 B alone does not say which coordinate space is used.
4. At 4D813–4D840 this stride participates in constructing 7FD0 header. Direct link to fetching data. Still no evidence that after fetch positions are multiplied by specified matrix.

Normal rejection strongly argues against standard lighting in these HALs. **Position transformation alone** can work without normals. Here evidence against it also includes missing SETTRANSFORM support, no identified matrix submission, and earlier trial result in document 12.

## 4. OpenGL as independent source

In Win98 6077, `TRIDICDF.DLL` starts from function-table copy described in [document 14](14-opengl-mesa-and-frame-time.md). Counter 150h is at 690D2770; function pointers start at 690D2774. Toshiba 6046 package does not provide its own ICD.

- `glLoadMatrixf` (slot 291, 69056740) goes through 69057960 to select model-view, projection, or texture matrix. `glMultMatrixf` (294, 690568C0) goes through 69057A70 and 690562B0 to call through +204C. At 69011E82, 6900BCA0 is installed there. Loop from 6900BD03 multiplies and adds components on x87. This proves CPU-side matrix composition.
- `glLightfv` (160, 690846E0) selects a light record of size 74h. Code 69061D1F builds active-light list at +2EA4. At 69060381 list is read, and 690603D5–690603F2 computes dot product of three components on x87, then compares result. This is more than just storing API parameters. It does not settle all ICD variants.

I separately compared ICD code sections using single-write mask from [tnlcompare.py](../tools/tnlcompare.py). Counts are addresses computed from `7F88` literals with full mask, not number of writes in a frame.

| ICD | Address count | 09004400 literal per file |
| --- | ---: | ---: |
| 9910 Win98 6077 and both 9910 and both 8820 NT | 53, identical sets | 0 |
| both 9960 NT | 57 | 0 |
| both XP4 NT, `tridicdm.dll` | 0 | 2 |

Four additional XP2 addresses are 2D50, 2D80, 2D98, 2DB0. They correspond to [texture address, row stride, and dimensions](08-3d-registers.md). In XP4 6294605 at 69010188 and 690101F5, code actually assembles header from 09004400 and writes to buffer. This validates method on driver with geometry support. Method misses packets assembled without such constants.

## 5. What desktop CyberBlade XP brochure changes

**Update after XP2 comparison.** [Document 18](18-xp2-and-viewport-6077.md) identified viewport parameter transmission into list in 6077 HAL. This is new evidence for second table row below.

In November 2001, Trident separately listed adaptive CPU/GPU T&L division and hardware support for setup formats. [Document 12](12-tnl.md) compares this statement with M1644 and M1672 materials. Manufacturer uses identical work-split formula for XP2. Related description justifies comparing generations but does not guarantee command compatibility.

**Most interesting clue is bridge between CPU calculations and rasterizer input.** Driver may take matrices and lights from application, calculate part on CPU, and pass rest to device in its own format. In that case, neither normal rejection in D3D HAL nor x87 matrix multiplication in ICD rules out GPU participation in other stages.

| Hypothesis | What to seek in code before emission | Existing constraints |
| --- | --- | --- |
| Position transformation | Matrix-dependent data goes to list outside vertex records. Positions remain object-space. | No SETTRANSFORM and no effect in XP4-port trials. |
| W divide only or screen mapping | Homogeneous/normalized coordinates and viewport parameters go to device. | In known 2818h format, X and Y are already pixels. Earlier RHW change did not move triangle. |
| Partial lighting | Intermediate data dependent on normal or light enters list. Need to identify where final vertex color is made. | Known records already contain diffuse and specular colors. Interpolating them alone does not prove vertex lighting. |

First trace sources of X, Y, RHW, and both colors backwards in 6077 ICD emitters and compare with 9960 ICD. Decisive point is last operation on each value **before** list write. If CPU already provides screen pixels and final color, that path needs none of these GPU operations. Other paths may still exist. Brochure does not specify silicon bug, lock, or microcode.

## 6. What could change the decision

Most useful would be a 9910 or M1644 driver with a working matrix path, or geometry-interface documentation. I would look for **two separate dependencies**. First: changing matrix causes GPU constants to be sent while input positions stay unchanged. Second: normals and light change cause GPU color calculation. First alone would justify considering partial acceleration. Shared PCI ID, desktop setting, and vertex-buffer support do not justify enabling caps.

In current project, preserve ability to replace transform stage before vertex packing. Do not make emitter or HAL depend on T&L existence. Separate desktop Blade XP ROM remains to compare.

## Reproduce extraction without running update

Vendor files and listings remain in ignored `work/tl/bios/`. From ZIP package with EXE header, extract `biofc61t.com` and `readme.txt`. Toshiba compression format in this file is blocks with prefix trees from +100h; see [comextract.c](https://github.com/LongSoft/ToshibaComExtractor/blob/master/comextract.c). [Local extractor](../tools/tecra_vbios.py) recognizes Tecra and Satellite images by SHA-256 and writes new file. Commands from repo root for a fresh package copy:

```sh
unzip -n work/tl/bios/4820v16.exe biofc61t.com readme.txt -d work/tl/bios
python3 -I tools/tecra_vbios.py work/tl/bios/biofc61t.com work/tl/bios/tecra.rom
i686-w64-mingw32-objdump -b binary -m i8086 -Mintel -D --start-address=0x67fc --stop-address=0x68db work/tl/bios/tecra.rom
```
