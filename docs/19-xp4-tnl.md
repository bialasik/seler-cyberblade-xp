# How XP4 implements T&L and what it says about CyberBlade XP (17.12.2026)

**The strongest similarity is six screen-mapping parameters.** XP4 has separate B6h–BBh state for them. Their order exactly matches what HAL 6077 for 9910 places in [7FD6](18-xp2-and-viewport-6077.md). Y scale sign, encoding, and send condition differ. XP4 also has separate paths for vertex program, matrix, lights, and data fetch. Separating these functions is essential when interpreting 9910.

**XP4 work model.** CPU composes matrices, prepares light parameters, and builds or selects program for current Direct3D state. Program, constants, and input-data descriptor go to GPU. This also happens for classic T&L interface without a game-written program. It matches transform and lighting description in Vertex Shader section of [Trident–XGI exhibit, pp. 27–29](https://contracts.justia.com/companies/trident-microsystems-inc-38452/contract/887617/). Static analysis reconstructs driver-side split. We did not decode full GPU instruction set or run cards.

**Supplement after ICD decompilation.** [Document 21](21-xp4-vertex-program-and-xp.md) describes instruction fields, four dot products, reciprocal W, and XYZ multiplication. It also shows switch between CPU lighting and GPU program, and comparison with 80 emitters in XP 6077.

## 1. Where XYZ and XYZRHW paths diverge

Examined one [package 6294605](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=1193b63e-4b4f-4d85-b1a5-92fe905da873) for XP4, PCI 1023:2100, version 6.4823-120. Addresses are hexadecimal VAs in local PE images. Short addresses belong to HAL `tridxp4.dll`, 690… addresses to ICD `tridicdm.dll`. Plus fields are offsets in respective library context unless another base is stated.

HAL DP2 table at file offset 9EBA8h contains address and record-length pairs. I traced draw from ID 18 (TRIANGLELIST, 71930) and format change from ID 47 (57D30).

| Stage | XP4 behavior |
| --- | --- |
| Vertex size, 16FB0–17031 | For XYZ counts 3 DWORDs, for XYZRHW 4. NORMAL bit adds 3 more. In [6077](18-xp2-and-viewport-6077.md), parser rejects this bit. |
| Path selection, 57F0B–57F7D and 7116C–711E8 | For ordinary FVF, condition `(FVF & 400Eh) == 4` recognizes XYZRHW. Then +E58 = 0. For XYZ, +E58 = 1. Position-class change sets 8 in mask +2C10. |
| Draw preparation, 71988, 71B19, 8FA0E | After data source selection, 8F9A0 calls 8F1E0, which selects viewport, program, and constants. |
| Application's own program | DP2 IDs 45–48 have separate entries. At 57E19–57EB9, path selection also depends on program object's +2398. +E58 = 0 alone does not mean vertex unit is disabled. |

For XYZRHW the driver may also prepare a program. At 8F25C–8F2D8 it checks key and, if needed, calls A74C0. Therefore, presence of a program packet, like buffer fetch itself, does not prove object-coordinate transformation.

## 2. Closest equivalent to 7FD6

DP2 #28 (595F0) updates rectangle; #32 (59300) depth range. 59490 initializes Z from 0 to 1. At 8F309–8F32B driver selects 59B20 for non-XYZRHW positions and 5A330 for screen-space positions. In first branch I reconstructed following fields for ordinary viewport.

| XP4 state | Field | Calculation in 59B20 | Write | 6077 equivalent |
| --- | --- | --- | --- | --- |
| B6 | +C88 | width / 2 | 59DC3 | +9E8 |
| B7 | +C8C | **−**height / 2 | 59E65 | +9EC, positive |
| B8 | +C90 | Zmax − Zmin | 5A0DB | +9F0 |
| B9 | +C94 | X + (width >> 1) | 59C7B | +9F4 |
| BA | +C98 | Y + (height >> 1) | 59D21 | +9F8 |
| BB | +C9C | Zmin | 5A164 | +9FC |

XP4 translations X and Y use integer halves. At odd dimensions they differ by half a unit from 6077 formula. Clipping rectangle is calculated separately by 59410. In 59BDB, change to 0Ch in mask +2C10 triggers XY calculations; in 5A049 mask 09h triggers Z. Bit 08h during FVF-class change therefore forces recomputation of both groups.

**Where B6–BB numbers come from.** Procedure 4D840 walks six masks from +998. For a selected field it reads value from table at +9B0, combines it with index shifted by 24 bits, then passes to list or MMIO 2810h (4D8C0–4D934). For +C88 index is `(C88h − 9B0h) / 4 = B6h`. These are stream state-word identifiers, not MMIO addresses.

XP4 shifts float32 exponent by −127 and preserves upper 24 bits of result for these fields. Positive zero becomes 400000h, 1.0 becomes 000000h. Visible e.g. at 59D5B–59DC3. For (0,0,1024,768) and Z 0…1, calculated words in order are `B6048000 B7844000 B8000000 B9048000 BA044000 BB400000`. This reconstructs the given input. HAL 6077 splits ordinary float32 into two halves with 7FD6h prefix.

**Control case in XP4 code.** For XYZRHW, procedure 5A330 at 5A468–5A560 sets both XY scales according to effective/input width ratio, Z scale to 1, translations to 0. Without resizing this gives **(1,1,1,0,0,0)**. There is also later exception for +28 = 0, zeroing Z scale at 5AB16–5ABC6. This shows why finding zero Z scale in 6077 alone does not settle whole path behavior. Link between that value and 9910 mode is missing.

## 3. From SETTRANSFORM to GPU constants

DP2 #36 (60290) sends matrices to context. For ordinary world, view, and projection types these are +2F38, +2F78, and +2FB8 respectively. Code 60363–60505 marks changes with bits 02h, 04h, and 08h in +E64. Texture matrices use bit 10h. At 8F474–8F48E, changes from mask 7Eh request sending constants 10h in +1680.

In 51470 → 51150, driver prepares block referenced by +E68. When +167C is nonzero, it multiplies world by view. In second branch it starts from view alone. Then, on matrix change, it multiplies result by projection. Pointer ADEA0 selects 50660 or 506E0, and ADEA4 selects 4FC20 or 4FC90 (1565B–15686). First pair performs multiplication, second transposition.

| Offset in block +E68 | CPU preparation | Location |
| --- | --- | --- |
| 000h–03Fh | Four matrix columns with projection, encoded as four vectors | 5119E–511BA → 50150 |
| 040h–06Fh | Three vectors from pre-projection matrix, when state requires | 5124C–51263 → 50320 |
| 070h–09Fh | Three vectors after inverse and transpose, matching normal transform | 51268–5129B → 4FD40, ADEA4, 50320 |
| from 150h | In matrix-mixing variant, groups of six vectors are copied | 512A0–513EA |

These calculations occur during state preparation. Sending four columns enables four dot products per position on GPU. Exact opcodes remain to be identified.

## 4. What CPU does with lights

DP2 #35 (5FA80) handles creation; #34 (5FBB0) handles data and activation. Table +2E94 stores identifiers, +2EB4 eight active-light pointers. SETLIGHT sets 40h in +E64. SETMATERIAL (5FE80) writes material at +2EF4 and sets 20h.

At 8F353, driver calculates a hash over 26 DWORDs for each occupied slot through 5FE10. For an empty entry it writes zero. Comparison with eight previous results may clear 40h at 8F411. When state needs update, 514A4–514BE leads through 510F0 to 4F660.

**Interpretation correction from document 12.** First light record starts at **vector 67**, although transfer-length formula starts at 68. At 4F683–4F6B7 address is `base + 430h + 60h × slot_number`. Driver fills 24 DWORDs with encoded zero and writes six vectors.

| Vector in record | Data |
| --- | --- |
| 0 | Negated direction and 1 |
| 1 | Position and 1. For directional light, normalized vector calculated from direction and view, plus 0 |
| 2 | Diffuse RGBA |
| 3 | Specular RGB and 0 |
| 4 | Ambient RGB and 0 |
| 5 | Attenuation coefficients and spotlight falloff parameter |

Outside records are tables at 3D0h, 3F0h, and 410h in block. CPU calculates, among other things, range squared, half-angle cosine, and reciprocal cosine difference (4F960–4FB18). There is no loop over model vertices here.

At 866AF–8673D, when 40h is set, minimum transfer length is `68 + 6 × (highest occupied index + 1)` vectors. For empty slots only it is 68. One light in slot 0 gives 74; one in slot 7 gives 116. Difference is **672 B** for same number of lights if other conditions do not enlarge transfer. Driver also considers +26A0 and thresholds of 12, 16, or 62 vectors. On path change it may force 128 vectors (57F63). Active-light count alone does not determine transfer.

## 5. Evidence HAL builds program

1. With +E58 ≠ 0, call 8F419 → 50AC0 leads to 59090. Procedure 58D10 assembles descriptor including format, light types, and active color components. Loop 590BA–590DD calculates 32-bit key from 128 bytes with table C0AF8. This is separate from checking changes in light numeric values.
2. 50ADB–50B26 checks current key +E48 and object +E4C, then searches cache through 58400 if needed. On new-variant build path, 5101A calls 7E370. This function assembles word pairs, ends stream, and writes count at +2038 in program object (7E53C–7E559). Call 510B7 → 58AD0 retains result.
3. 8F820–8F862 has two program-emission paths, depending on +23E0 in cache entry. Variant directly visible at 85F20 passes two DWORDs per counter unit. Second uses 575D0.
4. 8F93E–8F950 independently decides whether to send constants. Data comes from +E68 for described T&L path and +1E8C for second branch 86670. In latter block, DP2 #48 writes application constants from offset of eight vectors. Send details at 86765–868E5.

| Header base | HAL observation | Procedure |
| --- | --- | --- |
| 09000400h | Data-fetch descriptors, two DWORDs per entry | 85D30 → 85E90 |
| 09004800h | Program stream, length in DWORDs | 85F20 |
| 09000800h | Additional block from program object +203Ch, counter +20BCh | 86110 |
| 09004400h | Constants, four DWORDs per vector | 86670 |

**Example of changing data start.** In buffer branch, DP2 #18 at 71979–71988 passes byte offset to 71080. This sets 04h in +1680, adds offset to address, and writes +CEC. 8F210–8F235 handles precisely bit 04h. Variant 85360 passes address divided by four. Only then 71B19–71BAD emits command 0A040000h with triangle count and subsequent indices from zero. XP4 therefore shows where start change is retained, which in [6077](18-xp2-and-viewport-6077.md) could disappear when descriptor is skipped.

## 6. Independent confirmation in OpenGL from same package

In ICD, 69020753–6902079D selects one of two ready blocks of 28 DWORDs and sets constant length to 16 DWORDs. Blocks at 690938B8 and 69093928 differ only in one bit in word #16, zero-based. Their first four pairs each have one of four bits set in same field. This fits writing four position components. Field meaning remains a hypothesis. Dynamic path also exists through 690207D6 and 69089243.

- 6901059A–690105B9 independently checks bits 04h and 02h at +5262. First calls 69010157, second 69010104.
- In short variant, 69010188–690101D7 emits 4×4 matrix after 09004410h. Inner loop reads every 16 B; outer loop advances start by 4 B. Exponent conversion is done by 6900FBB2. In turn 69010120–69010152 sends 09004800h with length and program words. Thus ICD can refresh matrix alone while preserving program.
- 6901203C–6901219C prepares three translations and three scales. In code 69010778–690107EC list order is B9–BB then B6–B8. At 69009811–69009875 complete constants for scale (1,1,1) and translation (0,0,0) are visible. This confirms both HAL-derived field numbers and encoding of zero and one.

## 7. What to carry into 9910 project

| Conclusion | Evidence strength |
| --- | --- |
| Six 7FD6 values may describe final screen mapping. | Strong functional analogy. Y sign, activation mode, and whether rev. 63h uses values remain open. |
| 9910 performs matrices and lighting per XP4 protocol. | No path from normals, matrices, and lights to program and separate constants block. [Previous trials](12-tnl.md) did not confirm packet compatibility. |
| Custom driver can separately track data source, format, parameters, and compute variant. | Directly useful on CPU too. Matrix change need not select new procedure, and start change must not depend on format change. |

**6077 check.** [Document 20](20-7fd5-and-vertex-buffer-6077.md) shows 0200h in 7FD5 is constant across all 14 emitters. For LVERTEX and TLVERTEX, identical 7FD0–7FD6 descriptors are possible. Main DP2 loop passes matrix and light commands to D3dParseUnknownCommand in Direct3D runtime.

### Materials and limits

- HAL SHA-256 `a72ced108408621039c3112b7b2c44fc715d8f0a4cb2f387de11c9dd140cd87a`. Ghidra 12.1.1, local `xp4_6294605`, scripts [ExportDecomp](../tools/ghidra/ExportDecomp.java) and [ExportListing](../tools/ghidra/ExportListing.java). Export covered 1052 identified functions. Decompilation of one, 4B4F8, failed. Not all indirectly called procedures were identified. DP2 entries and addresses were also checked in PE and x86 disassembly.
- ICD SHA-256 `f3fc4558fdb46116ef0ede9a6a9657b732132a834fd387d9adb5a740399bba13`. Initial analysis with `i686-w64-mingw32-objdump` and PE data read. Further Ghidra decompilation is described in document 21.
- In XP4 HAL, literals 09004400h and 09004800h occur 1 and 2 times respectively; in ICD, 2 and 1. In corresponding 6077 files both occur zero times. XP4 HAL lacks literals 7FD50200h and 7FD60000h. These counts apply only to exact constants. Functional conclusions above derive from data flow, not signature counts.
