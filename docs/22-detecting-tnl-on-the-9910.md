# How to detect T&L bypassed by the 9910 driver (17.12.2026)

**Goal is to detect an operation performed by the 1023:9910 rev. 63h chip itself.** Vendor driver may never use it. It is enough for us to learn how to supply data, observe result, and synchronize. Below is analysis of existing captures and a plan for future experiments. No new hardware trials were run.

[Session plan and evaluation criteria](23-black-box-tnl-test-plan.md) contain concrete lists, controls, predicted readbacks, and conditions for stopping Tecra research.

Three questions must be answered separately.

1. **Is the circuit present on this silicon?** Physical documentation for the exact revision may answer this even if circuit is disconnected.
2. **Can work be submitted to it?** Need repeatable result dependence on input and state, excluding CPU computation.
3. **Would driver benefit from it?** Only here do correctness after context change, compatibility, and state-transfer cost matter.

If two silicon variants behave identically for every available input, software alone cannot distinguish them. This applies, for example, to a block permanently disconnected from bus. Always describe a negative result together with mode and revision.

## 1. First clue from data already available

In [GEOPROBE](../tools/tecra/bench/geoprobe.c), before each trial, format FFC3E020h was set: five words per vertex. Short descriptor from 7FD0 through 7FD4 has **exactly five words**. If parser treats these as ordinary vertex data, next X falls at 7FD5. Following two words provide an independent prediction.

| Capture from `work/tl/geo-d.txt` | X at 2A00 | Y at 2A04 | Z at 2A08 |
| --- | --- | --- | --- |
| twice | 7FD50000 | FFC3E020 | FFE88081 |
| 32 bytes | 7FD50000 | FFC3E020 | FFE88081 |
| command first | 7FD50000 | FFE88081 | FFC3E020 |
| 20 bytes | 7FD50000 | FFE88081 | FFC3E020 |

Changing order of command and format also swapped Y and Z readbacks. Changing buffer stride 20 ↔ 32 B did not. This fits model where stream is fetched as vertex data. It remains possible hardware consumed first five words differently. X alone cannot settle it.

**Important length difference.** After shared 24 DWORD state, variant with one triangle has 12 DWORDs. Two triangles produce 15, 16 after alignment. Variant with NOP before descriptor has 13, also 16 after alignment. In logs `geo-a.txt` and `geo-g.txt`, short trial leaves old X. In longer `geo-d.txt` and `geo-n.txt`, 7FD5 appears. Threshold 15 matches three records of five words. This is a hypothesis about when result appears. Alternatives are list alignment and latch delay. Do not assume NOP is neutral inside incomplete record.

## 2. First establish what the chip actually reads

**Priority 1. Shift record boundary.** Most informative trial before matrix search. First, using known direct data, establish which vertex and what delay 2A00 and 2A40 show. Give each a distinct X, Y, and color. [TLPROBE](12-tnl.md) history shows a single readback may be stale.

Then compare same descriptor start with preceding five- and seven-word format. Each time preserve valid start boundary, same DMA length, and subsequent word order. First reproduce known short-descriptor case. For long [6077](20-7fd5-and-vertex-buffer-6077.md) descriptor, assuming all words from 7FD0 are data, predicted next record starts are:

| Size | DWORD indices from 7FD0 | What should land at X position |
| --- | --- | --- |
| 5 | 0, 5, 10, 15 | 7FD0, 7FD5, halves 4 and 9 of 7FD6 |
| 7 | 0, 7, 14 | 7FD0, halves 1 and 8 of 7FD6 |

Indices start at zero. Choose coefficients so predicted fragments differ bitwise. Compare complete XYZ triples, considering numeric conversion identified in controls. If boundaries shift according to table, there is no basis to search for matrix effect in image in this mode. If boundaries do not depend on old format, also check hypothesis that unknown command was skipped. Marker disappearing from slot alone does not prove command execution.

**Priority 2. Prove fetch without relying on image.** Custom buffer should contain two sets of unique finite coordinates and colors whose bit patterns are absent from list. Keep list identical and same address. After previous work completes, change only buffer contents A → B → A and ensure write visibility as in [agplist.h](../tools/tecra/bench/agplist.h). A second control changes only indices with one buffer content.

- Values in 2Axx or image following buffer data and indices would confirm fetch. It could still be only XYZRHW fetch.
- If there is no image and no 2Axx trace, an additional observation would be passive AGP transaction capture on a machine with accessible bus. Buffer, list, and textures must occupy disjoint ranges. Changing indices should move reads between distant buffer regions after accounting for prefetch. Traffic to buffer proves at most DMA. Physical bus access on Tecra board may be impractical.

This does not require working T&L in original driver. Distinguish GPU-visible address from linear address, check full index coverage and stride per document 20.

## 3. Measure chip function before naming bits

**Priority 3. Separate viewport, W, and clipping.** After confirming data path, keep fixed clipping rectangle; disable textures, fog, blending, backface rejection, and Z test. Observe full target. Keep separate screen-space and CPU controls for each model. Use asymmetric triangle inside viewport, then change only one of six 7FD6 coefficients. First series changes X translation by 8. Second changes X scale with fixed center. Translation of all three edges and change in their slope provide more information than pixel count or clipping change alone.

Calculation example for 128×128 target, X scale 64, X translation 64, input X=1/4, and fourth component q. Other vertices should be distinguishable, e.g. XY (−1/4,−1/4), (1/4,−1/8), (0,1/4). Changing q of one vertex gives three distinct predictions.

| Chip behavior | q = 1 | q = 2 | q = 1/2 |
| --- | ---: | ---: | ---: |
| Map X to screen only | 80 | 80 | 80 |
| Treat q as W and divide X by q | 80 | 72 | 96 |
| Treat q as RHW and multiply X by q | 80 | 96 | 72 |

Values are geometric coordinates before pixel coverage rules. If input is already screen-space, these small coordinates may yield blank image. Therefore, never treat blank image as result for any row. Confirming division also requires position to remain after multiplying all XYZW of one vertex by same positive scalar. Separately test Y sign, Z scale, and Z translation with controlled depth buffer. Lighting and matrices are not needed for these tests.

**Priority 4. Search for matrix by changing axes.** Once candidate constants bank and loading method are identified, first change after identity matrix should be shear `X′ = X + Y/2`. Two vertices with same X and different Y move differently. Six independent viewport scales and translations cannot reproduce this relation. Changing sign and returning to identity must reverse effect. Next test `X′ = X + Z/2`, then effect of component on W. Keep vertices, indices, map of fields, and viewport bit-identical. Confirmed shear proves axes are mixed. Only a series of independent coefficient changes can establish a full 4×4 transform.

**Priority 5. Separate lighting from color interpolation.** After normal input and light parameters are identified, choose one directional light, diffuse material, zero ambient, emission and specular. Vertices have identical color but normals +X, −X, +Y. When light direction changes +X to −X then +Y, brightness maximum should move between vertices. Compare both sign conventions. With light disabled, effect should disappear.

Additionally, at edge between +X and −X, interpolation of two lit vertices at midpoint is about 1/2. Clamping negative dot product only after interpolation yields 0 there under linear interpolation without normalization. Compare pixel band on both sides of midpoint with fixed W. This helps distinguish vertex lighting from texture or fragment calculations.

## 4. Where to look for an input the driver does not use

| Method | Potential finding | Limit of inference |
| --- | --- | --- |
| Chip validation materials | Search factory 3D patterns, stream–expected CRC pairs, production-test descriptions, revision errata, TRM and SPG. Best find would be block name plus enable condition and input data | Self-test result or model name alone does not identify operation |
| 256 KiB VRAM queue as possible write trace | [ENGTEST q](05-testing-on-the-tecra.md) indicates working 2D write queue. On a dedicated area one could check whether recognizable address–data pairs remain after ordinary MMIO work. First compare two known 2D states, then known 3D write | Unknown whether queue preserves contents or where it operates. It may contain only input commands. Do not assume it stores decoded AGP result. Do not combine modes blindly |
| Photograph of exact revision structure | Compare already exposed chip photos, mask marking, repeated compute blocks, connections to data fetch and setup. Also search published die plans and design docs | Photo or similar block shape alone does not prove T&L. Strong evidence requires linking multiply-accumulate logic to positions, constants, and output path. No Tecra modification |

I would not restrict search to a program like XP4. A fixed-function unit only needs input data, operation state, and path to setup. [Trident–XGI exhibit, pp. 26–29](https://contracts.justia.com/companies/trident-microsystems-inc-38452/contract/887617/) separately describes setup, lighting effects in rasterizer, and programmable geometry in XP4. It does not specify interface of undisclosed 9910 block.

## 5. Stop rule

At this stage, most valuable distinction is between **reading list as vertices, skipping packet, and actual fetch from buffer**. In parallel, search physical and factory data. No useful 7FDx closes this observation path in tested mode. It does not settle a separate port or circuit existence.

[Previous trials](12-tnl.md) stalled. Do not sweep random MMIO registers, guess DMA addresses, or change clocks or straps. Future trials need dedicated buffers, controls before and after, full initial input state capture, timeout, and stop after sync loss. Original 6046 and 6077 have different structure layouts. Do not transfer tool offsets between them.
