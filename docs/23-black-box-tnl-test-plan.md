# Black-box T&L research plan for CyberBlade XP 9910 rev. 63h

17.12.2026 · Toshiba Tecra 8200 · Win98 SE · HAL 6046 in new mode · RGB565

**The first session should determine whether the chip treats 7FDx as a buffer descriptor or as vertex coordinates.** The first evidence of useful functionality is a result depending solely on contents of the specified buffer. Transformation trials begin after data path is confirmed.

**Update 18.12.2026.** [Results and K2 correction](24-tnl-measurements-9910.md). Original plan follows. Do not run K2 with a single vertex after a triangle or lists leaving an incomplete primitive. Calibration in this form caused a stall. Use full VBTRACE triangles. Labels below identify trials, not switches in existing programs. [Document 22](22-detecting-tnl-on-the-9910.md) describes hypotheses; [document 12](12-tnl.md) has historical results and limitations.

## 1. Order and decisions

| Stage | Question | Gate | If gate fails |
| --- | --- | --- | --- |
| K | Are image, format, and readbacks reliable? | K0–K2 match references | Fix tool. Do not send 7FDx |
| P | Do data boundaries depend on preceding format? | P trial completes and repeats without losing synchronization | End session after stall. If stable result like direct data, consider second descriptor variant |
| B | Does GPU fetch specified records? | Buffer contents and indices independently control result | Close this path. Investigate address source and initial state |
| V | Does GPU transform coordinates to screen? | Translation and scale work per separate references | Check screen-space model and W without viewport |
| W | Does chip divide by W or multiply by RHW? | Three predicted images and equivalence control | Report only confirmed operations |
| M, L | Does GPU mix axes or calculate lighting? | Known setup method for relevant state and reference match | Mark missing known input. These trials are currently blocked |

M and L are independent. If a separate geometry port is found, begin with its own input control. Working 7FDx is not required in that case.

## 2. Prepare before first session

**Ready.** [TLPROBE](../tools/tecra/bench/tlprobe.c) has format calibration and record-boundary trial. [GEOPROBE](../tools/tecra/bench/geoprobe.c) has 64×64 image control, collects selected slots, and can send a short descriptor. `c` mode in each is suitable for separate machine check. TLPROBE also uses palette, so do not mix it into P timing.

**To implement.** Separate measurement program based on [agplist.h](../tools/tecra/bench/agplist.h), without HAL or ICD changes. Current `draw()` always synchronizes with FFC3E020h, while mode `d` changes more than one parameter. Code 11 combines different causes. New program should meet five conditions.

1. One tested variant per run, with controls before and after. Comparison sequence A–B–A consists of three identified runs with identical initial state. If buffer or target address changes, discard pair or run as three separate lists within one reservation with controls between them. Record actual differences.
2. Build list in RAM before sending. Save plan and case ID to disk before taking lock. Collect actual list words, buffer, and image into RAM; write files after releasing lock. Existing plan with no result means interrupted trial.
3. Separate synchronization format from format inside list. Record DWORD count before and after alignment. Make padding explicit. Do not insert markers inside unknown record.
4. After idle, collect 2370h, 2800h, 2818h, 281Ch, and every DWORD from 2A00h through 2AACh. Preserve target image in RGB565 without row padding. Count pixel differences, bounding box, and pixels per color. Readbacks known from [MMIOSCAN](08-3d-registers.md) are enough.
5. Report DMA completion, post-trial state, control validity, and hypothesis match separately. Exit code 0 is not proof of T&L.

### Mandatory machine conditions

- Save work before session, close 3D applications, and tell user type of trial, expected duration, and hang risk. Render to offscreen surface. No automatic series after an error.
- Confirm ID, revision, active HAL and original version, new mode, 16 bpp without dithering, no other GPU owner, and empty ring. Check `borrow()` conditions, G+56h bit 18, and active AGP address. Tool offsets apply to 6046. From 6077 use only command descriptions.
- Keep surface locked, check its address, pitch, and VRAM range. In first MiB of borrowed buffer, list takes at most 4 KiB; VB starts at +10000h. Check bounds and no overflow for every index, including after changing stride. Compute GPU address from current reservation. Do not copy addresses from old logs.
- Keep WC write-buffer flush, five consecutive idle reads, and 200 ms limit in `wait_done()`. This limits active waiting, not a blocked MMIO read.
- After timeout, synchronization loss, or buffer violation, **end session**. Do not send even a control list or overwrite memory GPU might still read. Preserve last capture. After recovery, start from K0. On normal finish, restore borrowed area and format once idle. Reinitialize 3D state before further use. Do not assume write-only registers were restored.

## 3. First session: controls K and parser P

### K0–K2

| ID | Stimulus | Expected result |
| --- | --- | --- |
| K0 | GEOPROBE control, background 1234h, green 07E0h, XY (8,8), (48,8), (8,48), Z=1/4, RHW=1 | 820 pixels, 0 differences from the historical mask, center (20,20) green |
| K1 | Same direct path, with the CPU multiplying X by 2 | 1368 pixels, 1132 differences from K0, 0 from the K1 reference. Returning to K0 gives 820 again |
| K2 | For each format below, supply three distinct records in sequence with X=8, 24, 40 and Y=12, 20, 28. Read the slots after each completed list and after an identical repeat | Establish slot assignment and latency. Readback must distinguish at least two consecutive known XYZ triples. If unstable, draw no conclusions from the slots |

For K2 records 0, 1, 2 use Z=1/8, 1/4, 1/2 respectively, RHW=1, and red, green, blue.
For the longer format use UV=(1/4,3/4). Each list has exactly 8 DWORDs. F5 has the format,
five data words and two copies of F5. F7 has the format and seven data words. Read back
after list completion and before the next synchronization. The layout at 2A80h differs
from those at 2A00h and 2A40h. Evaluate them separately.

### Constants for the P cases

* F5 = FFC3E020h, F7 = FFC3EC20h. A separate synchronization list contains 32 copies of the chosen format. Check the low 18 bits of 2818h.
* Use the 24 DWORDs of state from GEOPROBE's `setup()` for a 64×64 target. Follow with the descriptor, command FFE88081h, format F5, DWORD indices 0, 1, 2 and 7FD04210h. In **both** cases, only the synchronization list changes the previous format. The command–format order follows the 6077 emitter.
* Use the 20 B record from K0. Short descriptor S contains the six words `7FD02C0B, 7FD1llll, 7FD2hhhh, 7FD33210, 7FD40004, 7FD50000`. The fields `llll` and `hhhh` are the low and high halves of the GPU buffer address.
* Extended descriptor E changes the last word to 7FD50200h and adds 12 words of 7FD6. For each float32, send the low 16 bits first, then the high 16. Start with (1,1,1,0,0,0), a hypothetical neutral viewport. Keep bit 9 and the word count coupled until the packet length rule is known.

### Submission order and predictions

| ID | Descriptor | Sync | Full list | Predicted XYZ of the **second** record if ordinary data starts at 7FD0 |
| --- | --- | --- | ---: | --- |
| P1 | S | F5 | 36 DWORD | 7FD50000, FFE88081, FFC3E020 |
| P2 | S | F7 | 36 DWORD | FFC3E020, 00000000, 00000001 |
| P3 | E | F5 | 48 DWORD | 7FD50200, 7FD60000, 7FD63F80 |
| P4 | E | F7 | 48 DWORD | 7FD63F80, 7FD60000, 7FD63F80 |

These predictions apply to the input words. K2 shows whether and where a given record
is visible. Unusual exponents may change in the latches. Compare the word positions
and the conversion observed in the control. A literal mismatch alone cannot establish decoding.

1. Run K0, K1, K0, K2, then P1 → P2 → P1. After each P, read back first, recover the record boundary and run the K0 control. If a valid triangle or data from the VB appears, proceed directly to B.
2. If a short list leaves stale slots, compare P1 and P2 with variants containing **two** sets of indices 0,1,2 each. Add one explicit F5 after the terminator for alignment (40 DWORDs total). Repeat in reverse order. Compare within each pair of equal length. Changing 36→40 also changes the index count, so this cannot establish a DMA threshold.
3. If the control works and S produced no fetch, allow P3 → P4 → P3 as a separate test. This is the first use of the 6077 extension on this machine. Do not blindly replay other register values from 6077.
4. If the state is valid after P, run B1 even with a blank image. If the predicted words shift as modeled for both formats and the VB data has no effect, classify this variant as **consistent with direct interpretation**.

### Checking for stale results

K0 and group A in B1 use the same positions. After the K0 control and before each P
and B, leave a known K2 record from outside the tested VB in the slots. Clear the
target to 1234h, verify the background by reading it back, synchronize, and record
the slots immediately before the test list. After the list, collect the result before
issuing any more commands. If the image remains blank and the slots look stale, repeat
once with a different K2 record and the same list and VB. If the readback follows K2,
mark it as **stale data**. If both readbacks agree despite different initial states,
check them against the P table and B1. Without a match, the result is inconclusive.

## 4. Second session. Identifying the data source in B

Use a stable P variant. Keep the base address, size, mapping, command, viewport and
rasterizer state fixed. The buffer contains six records. Group A has the XY positions
from K0. Group B shifts A by (+8,+4). Initially all vertices are green. Both masks
cover 820 pixels, so pixel counts alone cannot distinguish the groups.

| ID | Variable | Sequence | Criterion |
| --- | --- | --- | --- |
| B1 | Only XY in records 0–2 | A → B → A, indices 0,1,2 | Byte-identical list. The image moves and returns, or the unique XYZ values in the slots follow the buffer contents |
| B2 | Only the three indices | Fixed VB with A and B, 0,1,2 → 3,4,5 → 0,1,2 | Image or slots select the corresponding group. Inspect the list diff |
| B3 | Only the color of records 0–2 | Green → red → green with A fixed | Identical mask, interior color 07E0h → F800h → 07E0h |
| B4 | Unused data | Change only group B with indices 0,1,2 | No change in image or selected coordinates |

Confirm every positive series in reverse order B–A–B after reinitialization. Compare
list bytes for B1 and B3 and VB bytes for B2. With a blank image, proof of fetch
from the slots requires two distinct coordinate triples from the VB that do not appear
in the list, plus successful B2 and B4. For this control, use different fractional
Z values in A and B with depth testing disabled in a separate series. Without a
reliable image, do not assess V or W from pixels.

**If there is no fetch**, first verify the mapping and address against
[document 20](20-7fd5-and-vertex-buffer-6077.md). The only planned alternative is the full
32 B variant with eight fields from trial `g`, plus extension E. Stride, mapping,
format and data all change together. Treat this as a separate configuration with
its own direct control. If this also fails, suspend investigation of this interface
until new evidence appears. Do not scan registers.

## 5. Third session: separate viewport and W

Only after positive B. 7FD6 requires working E variant. Target 128×128, fixed clipping bounds, no textures, fog, depth test, blending, dithering, or backface rejection. Resizing requires new controls at same resolution. Before using normalized coordinates, test screen-space triangle from B.

**References.** For each model, calculate screen XY on CPU and draw through known direct path. Compare full image with this reference. Expect zero differences. If differences are only on edges, report count and retain result as ambiguous until coverage rule is explained. Do not choose tolerance after seeing results.

Input V0 is XY (−1/4,−1/4), (1/4,−1/8), (0,1/4), Z=1/4, q=1. q means fourth field without assuming its semantics. 7FD6 coefficients in order from [document 18](18-xp2-and-viewport-6077.md) are (64,48,1,64,64,0).

| ID | Only change from V0 | Predicted screen XY for positive Y axis |
| --- | --- | --- |
| V0 | none | (48,52), (80,58), (64,76) |
| V1 | X translation 64 → 72 | (56,52), (88,58), (72,76) |
| V2 | X scale 64 → 32 | (56,52), (72,58), (64,76) |
| V3 | Y translation 64 → 72 | (48,60), (80,66), (64,84) |
| V4 | Y scale 48 → 24 | (48,58), (80,61), (64,70) |

For negative axis compare with second set `Y = translation − scale × y`. Return to V0 after each variant. Viewport proof requires translation and scale change in corresponding axis. Image loss from clipping alone is insufficient.

**W1–W3.** Change only q of second vertex. For positive Y axis predictions below; other two vertices must remain fixed.

| Trial | q | Ignore q | Divide by q | Multiply by q |
| --- | ---: | --- | --- | --- |
| W1 | 1 | (80,58) | (80,58) | (80,58) |
| W2 | 2 | (80,58) | (72,61) | (96,52) |
| W3 | 1/2 | (80,58) | (96,52) | (72,61) |

W4 independently checks result. Double second vertex XYZ. For divide-by-q model use q=2; for multiply model q=1/2. In both cases image should return to W1. If V has no effect, use separate screen-space triangle (8,8), (40,16), (8,48) with same q. Three possible second-point positions are (40,16), (20,8), and (80,32). If B works only for S, use only that version.

## 6. Conditional later sessions

**M requires identified matrix-loading method.** XP4 port address alone does not provide it. With fixed VB, q=1, and fixed V0, set identity, X shear by +Y/2, identity, shear by −Y/2, identity. For positive X axis and three V0 points, expected X values in order are (48,80,64), (40,76,72), (48,80,64), (56,84,56), (48,80,64). Then change dependence to X+Z/2 for different Z. VB values and map must stay identical. Evidence of mixed axes is not enough to claim full 4×4 matrix.

**L requires recognized normal and light-direction inputs.** Fixed positions, white diffuse, black ambient, emission and specular, normals +X, −X, +Y. Directions +X, −X, +Y should move maximum between vertices in turn. Compare with CPU-calculated colors for both light-direction sign conventions. In control disable light and repeat direction change. On edge between opposing normals, also compare interpolation per [document 22](22-detecting-tnl-on-the-9910.md). If normal format is unknown, do not substitute color words.

## 7. Evidence format and completion

One directory per trial under `work/results/tnl/<session>/<id>-<repeat>/`. Files below specify new program.

| File | Contents |
| --- | --- |
| `plan.txt` | ID, hypothesis, variable, predictions, versions, ABI, target settings, and risk |
| `sync.bin`, `list.bin`, `vb.bin` | Actual inputs with alignment, lengths, and addresses in report |
| `pre.txt`, `post.txt` | State before/after, slots, time, synchronization and control result |
| `image.565`, `reference.565` | Image and selected reference with size metadata |
| `verdict.txt` | Difference count per model, changed DWORD list, result, and allowed next step |

Distinguish **confirmed**, **contradicted in this mode**, **unresolved**, **interrupted**, and **no known input**. Final report should have separate rows for parser, fetch, viewport, W, matrix, and lighting. Do not change caps or production path based only on B, V, or W result.
