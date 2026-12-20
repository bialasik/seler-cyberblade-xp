# XP4 and CyberBlade XP: where the driver passes T&L to the GPU (17.12.2026)

**I found a shared architectural fragment in both OpenGL drivers.** Vertex preparation functions in XP 6077 and one XP4 path implement almost the same algorithm. Even at different offsets, the same computation requests and calls through function tables can be recognized. XP4 has a second set of procedures too. Selecting it removes normal transformation and lighting color calculation from CPU work. At the same time, ICD builds a GPU program and passes it the corresponding constants.

**Most important clue for 9910** is separation of projection and viewport. In XP4, XYZ division by W can be identified in GPU program before screen scale and translation are applied. Similarity of 7FD6 to six XP4 fields applies to last stage. It is not enough to assign W division, matrix multiplication, or lighting to 9910.

## 1. Recognizing the same stage at different addresses

VA below are from OpenGL ICD. Both libraries have same image base. Offsets refer to context unless vertex record or matrix is specified.

| Function or field | XP 6077 | XP4, CPU-compute variant | XP4, program-generation variant |
| --- | --- | --- | --- |
| Select procedures for 2, 3, and 4 components | 6905A510 | 690207FB | 690207FB |
| Three pointers | +20BC, +20C0, +20C4 | +2848, +284C, +2850 | same three fields |
| Procedure addresses | 6905A700, 6905A7F0, 6905A8E0 | 69036300, 6903642C, 6903655B | 69024987, 69024B0A, 69024C88 |
| Valid-data mask in record | +30 | +B8 | +B8 |
| Lighting state | +494 bit 40h | +4EC bit 40h | +4EC bit 40h |
| Matrix object | +3390 | +417C | +417C |
| Polygon color calculation | call through +20F0 | call through +2894 | choose input color or material |

Most informative is comparison of **6905A8E0, 6903655B, and 69024C88**. All three calculate missing data as requested bits minus already-valid bits. At end they mark those bits valid in record.

- For 10h, all may call function at matrix object +50. A CPU-side call like this is consistent with T&L use.
- For 08h, first two calculate auxiliary normal component `−dot(N, XYZ) / W` in relevant case and call function at +A0 on data from matrix object +54. Bit 10000h in state enables extra normalization. That branch is absent in 69024C88.
- For 01h and 02h, first two call color procedure. In 69024C88 with lighting active, a material component is selected according to +348. For 1201h source is diffuse at +378. Result goes to record +20 or +30. Function does not iterate over lights.

### What causes the switch in XP4

69008062 installs 6901239D at +27C0. In its state-update branch, bit 0 at +5234 depends among other things on whether masks +4B1C and +4B10 match and mode 1C00h at +9B4. Bit 1 depends on texture state. After adding 3Ch, checks for +5238, +523C, and +5240 reduce in this run to requiring both low bits. Results are 2 or 0. Exception: zero byte at +521C forces three twos.

In 690203BE, at least one two leads to 690207D6. Same condition in 690207FB selects right column of table, and in 69010157 selects sending dynamic constants block. **One shared decision for three different operations** connects changed CPU work with a specific program. Variant with three zeros also sends program and position matrix. Work can thus be split independently for position and lighting.

### Closest equivalent in XP

In 69011E00, installation of 69013BC0 at +2038 is visible. This function compares masks +3828 and +381C, checks 1C00h at +6A4, and texture-object parameter +50. XP has two texture stages, XP4 has four. Similarity therefore extends to draw-path selection conditions.

In XP, result affects +2CD70 and +2CD74, +2CD78, and +2CD7C. At 69014200, zero values allow installation of 6907F300 for relevant primitive groups. This path still obtains pointers from +20BC…+20C4. In direct writes to these three fields I found only two sets in 6905A510. When +2DD4 is zero, all point to empty 6906A450. Otherwise they point to three left-column functions. Empty procedure does not prove GPU delegation. It has no identified generator or constant submission alongside it. Indirect writes and other paths remain possible.

## 2. What XP4 position program proves

In [document 19](19-xp4-tnl.md), first four DWORD pairs from ICD were a hypothesis. They can now be read through two independent operation encoders in HAL and ICD from same package.

| Driver operation | XP4 HAL | XP4 ICD |
| --- | --- | --- |
| Build operation with two sources | 7C850 | 69089DF6 |
| Four-component product / three-component variant | 7D020 / 7D000 | 6908992B / 69089911 |
| Encode one operation | 7D710 | 6908A1B4 |
| Assemble groups and mark end | 7E370 | 6908A059 |
| Encode source component selection | 765C0 | 6908F6E5 |

Each operation takes two DWORDs, marked A and B below. Both generators place two operations in a group. Unused space may contain operation 0. At end they set bit 0 of B word **in both operations of the final group**. This does not imply cycle count or degree of parallelism.

| Bits | Meaning recovered from encoder functions |
| --- | --- |
| A 0–4 | Operation number. 76390 and 6908F5CE |
| A and B 5–10 | Two destination fields. 76450, 76470, and 6908F62B, 6908F639 |
| A and B 11–14 | Separate XYZW write masks. 76490, 764B0, and 6908F649, 6908F657 |
| A and B 15–22 | Two source numbers. 7CD50 with 764E0 and 76500 splits constants 00h–7Fh and inputs 80h–8Fh |
| A and B 23–30 | Two bits per component selection. E4h means XYZW, FFh means WWWW |
| B 2–3 | Flags from +8 and +C of intermediate operation. For operation code 9, the three-component variant clears the second flag. |

This is a partial description. An operation with a third source may use part of the next pair (7D710). Arithmetic names below follow data flow, masks, and consistency with numbering in local `d3d8types.h`. I do not assume the whole instruction set matches Direct3D.

### Short program at 690938B8 and 69093928

- Operations 0–3, zero-based, have code 9, input 80h, constants 0–3, XYZW selection, and masks 1, 2, 4, 8. They write one component each to destinations 0Fh and 11h. Constants are supplied by 69010157, which reads four matrix columns from +A8 of object +417C. This is strong confirmation of four DP4 operations.
- Operation 10 has code 6, source 9Fh with WWWW selection and W mask for destinations 0Fh and 10h. Operation 12 has code 5, sources 9Fh and A0h, selects WWWW from second, and writes XYZ to 10h. This corresponds to **RCP(W), then multiply XYZ by reciprocal W**. Same dependency chain is built by HAL 989B0 and ICD 6908FE95. Both also show explicit link between these operations through fields +38 and +3C.
- Only difference between two programs, bit 20 of word 16, changes first source of operation 8 from A8h to 88h. Selected by texturing state +3CF4. Position arithmetic stays identical.

Reconstruction indicates simultaneous preservation of homogeneous position and post-divide result. The generator alone does not settle later clipping locations or meaning of each output port.

## 3. Full OpenGL variant in XP4

690207D6 leads through 6908842C (select or build program), 690887CA (constants), and 69089243 (pointer and length). Group placement is confirmed from both sides. 690899CB assigns operand numbers, while 69088D64, 69089124, and 690891C6 write data into corresponding 16 B vectors from +563C.

| Vectors, zero-based | Role in dynamic ICD variant | Evidence |
| --- | --- | --- |
| 0–3 | Model-view matrix | Source +417C. 6908FDFD generates four DP4s to intermediate position |
| 4–6 | Normal transform | Data from +54 of model-view object, optionally rescaled. 6908FFE6 uses three operations with fourth component disabled |
| 7 | Global ambient | 69088961 reads three values from +350 |
| 8–11 | Front-side material | 69088878. Diffuse, specular, ambient, emission, and shininess |
| 12–15 | Projection | Source +4184. 6908FE95 uses intermediate position, generates four DP4s, and divides by W |
| 17–20 | Back-side material | 69088878 when +361 active |
| 27–74 | Eight light slots, six vectors each | 69088A65. DWORD start is 108 + 24 × light index |
| 75–76 | Two auxiliary vectors with XYZ of (0,0,1) and (0,0,0) | 6908881F when at least one light prepared |
| 93–108 | Four texture matrices | 69088E69 in matrix-copy branch |

**The same constant number does not always mean same matrix.** In short program, 0–3 already cover projection. In full variant, after first transform an eye-space position is available. Second matrix lets it be used for lighting before homogeneous position is produced.

### Identifying lighting execution

1. 6908842C transfers bit 40h from +4EC to +860 of generator object. 6908C396 makes normal-transform construction conditional on this field. Count of set bits in low byte of +500 gives light count.
2. With lighting enabled and no active lights, 6908EA6B is called. For 1–4 lights, generator 6908EF8D receives group 0. Above four, group 1 is added. Analogous split in HAL is 50AC0 → 82980. Code builds operations in groups of up to four, which does not establish number of physical units.
3. 6908EF8D distinguishes, among other things, zero and nonzero W component of light position (+3C of its record). 6908D3C8 shows building a vector difference and a three-component vector self-product. 6908E0C2 and 6908E22F differ in use of multiplication before summing. These functions return operation descriptions passed through 6908A059 to program. CPU-side parameter calculations alone should not be equated with calculating every vertex color.
4. When lights changed (2000h at +2744), 69088961 walks eight bits of +500, reading records of 74h bytes from table at +408. 69088A65 expands them into constant vectors. HAL and ICD both use 24 DWORDs per light despite different starts, vector 67 and 27 respectively.

### State update cost

In dynamic branch, 69010157 sends `4 × (1 + value at +5E6C)` DWORDs from start of block and zeros +5E6C. When refreshing even one light, 6908881F raises this index to at least 76. That is **at least 1232 B** of constants, regardless of light index. Texture-matrix branch sets minimum to 109, or 1760 B. For comparison, short variant sends 64 B of matrices. This count excludes headers and concerns state change, not every triangle.

## 4. Where XP 6077 receives completed result

I also traced other side of common interface in XP to check what hardware receives in recognized paths.

- **Position.** 6907F300 selects matrix function from +F0, +F4, or +F8 under +E84, position-check procedure under +E88, and preparation of remaining attributes under +E8C. 6907AD30 processes 160 B records using matrix at +A8. Variant 6909DEC0 from 6905A510 checks bounds against W, calculates its reciprocal, and if not rejected writes transformed XYZ to record +40…+48 and RHW to +4C. It uses six context fields +450…+464.
- **Color.** 69061F50 selects, among others, 69060B40 at +20F0. This function reads normal from vertex record +10…+18, walks list +2EA4, and writes four components at +80 or +90. In 6901AFF0, color pointer at +34 is set to data from +80 and emitter called through +2D054.
- **List.** 69014520 selects +2D054 from table 690D2398. At index 17, 690D23DC contains 6902A560. This variant takes screen-space X and Y, accounts for half pixel and window origin, multiplies RHW by texture Q, packs color from +34, and divides texture coordinates by Q. Buffer at +2CD84 receives results of these operations. This is an example of matching data layout between procedures. It does not establish how often applications select this entry.

### Does any variant pass position before W division

I checked 40 consecutive nonzero addresses in PE from 690D2398 and 690D2460. Both tables are selected by 69014520 when +2CD80 equals 1. Each of 80 targets has Ghidra decompilation and references buffer +2CD84. First-vertex read layout is identical in both tables. Entries below are decimal, zero-based.

| Indices in each table | X, Y source | Additional texture data | Read RHW from +4C |
| --- | --- | --- | --- |
| 0–7 | +40, +44 | neither of the UV selection methods below | no |
| 8–15 | +40, +44 | set selected by +2D04C | no |
| 16–23 | +40, +44 | set selected by +2D04C | yes |
| 24–31 | +40, +44 | two sets, Q from +6C and +7C | no |
| 32–39 | +40, +44 | two sets, Q from +6C and +7C | yes |

In each group of eight, index bit 0 corresponds to reading color pointer from +34, and bit 1 to reading Z from +48. During procedure selection 69014520 adds 16 for nonzero 0300h group in +2CED4 and 8 for bit 4000h. Distinction is directly visible in pair 69021220 and 69029D20. Both fetch screen-space X and Y and divide UV by Q. Second additionally emits RHW × Q.

**All 80 procedures read screen-space X and Y.** I found no direct read in any of homogeneous-position fields +20, +24, +28, +2C from vertex parameters. Omitting RHW in some formats also does not imply card takes over position division. This result is for two specific tables and direct references visible in C. I do not assume every entry is reachable in every mode.

## 5. Comparison limits and next direction

In both HALs and both ICDs, I also searched data without assuming address, operation number, input number, or packet header. Criterion: four operations every 8 or 16 B with same opcode, shared first destination and source, four distinct second sources, and write masks 1, 2, 4, 8 in any order. Given XP4 field layout, only two short XP4 ICD programs match. **XP4 HAL alone also yields zero**, although it contains a generator. This limits value of negative XP result. Scan does not cover other field encodings or programs created at runtime.

Most useful further comparison concerns fetching data from buffer through 7FDx in 6077 HAL. This path bypasses described OpenGL emitters. Decisive clue would be driver selecting two different position sources before and after W division together with changing viewport parameters. I found no such selection in traced XP paths. Physical capabilities of 9910 rev. 63h remain open.

### Materials

Ghidra 12.1.1, local project `xp4_6294605`. For `tridicdm.dll` decompilation I used FixupFunctions, RepairCode, ExportDecomp, and ExportListing scripts from [tools/ghidra](../tools/ghidra/). Export covered 3194 functions. Pointer and index types in decompilation may be wrong. For example, in 69088A65 I verified light-index calculation in Ghidra listing. Table addresses and contents of completed programs were checked directly in PE files.

SHA-256 of both XP4 libraries in [document 19](19-xp4-tnl.md), 6077 HAL in [document 18](18-xp2-and-viewport-6077.md). 6077 ICD `TRIDICDF.DLL` SHA-256 is `5d15af1ff9bb78843f240aa22262f69b6dd254f5145cb3e940f30cb14be21f4f`.
Static analysis only. Driver was not run and no hardware tests were performed.
