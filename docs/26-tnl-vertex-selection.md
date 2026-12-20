# What 2A00h shows and how 9910 accepted a 7FDx descriptor

19.12.2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL 6046

**In tested triangles, the card shows XYZ of the upper vertex in 2A00–08h and 2A40–48h. For a flat top, it chooses the left one.** This rule explains why [D1–G trials](24-tnl-measurements-9910.md) showed words from different places in the descriptor. Their positions can be predicted from pre-trial state and list alone, without reading vertex buffer. This strongly supports interpreting the descriptor as direct data. Physical presence of T&L on 9910 remains open.

**Further measurements.** [Document 30](30-tnl-command-retention-and-rejection.md) distinguishes 8000h and 4600h continuation on ordinary vertices. It also explains why new XYZ and old RHW can be read after triangle rejection.

## Hardware control

[VBTRACE](../tools/tecra/bench/vbtrace.c) in KY and KM modes draws ordinary green F5 triangles to offscreen 64×64 RGB565 surface. Each series starts and ends with K0. We did not resend 7FDx. No VertexBufEnable, clock changes, or driver installation.

| Series | Points in pixels before permutation | Visible XY | Green pixels |
| --- | --- | --- | ---: |
| Y3 | (8,8), (48,28), (8,48) | (8,8) | 800 |
| YM | (48,8), (8,28), (48,48) | (48,8) | 800 |
| Y2 | (8,8), (48,8), (8,48) | (8,8) | 820 |
| YU | (8,8 + 2⁻²⁰), (48,8), (8,48) | (48,8) | 780 |
| YQ | Y2, then 4600h exchange with new (48,48) | (48,8) | 1600 |

In first four rows, each of six permutations produced identical image within its group. YM separates minimum X from minimum Y. In YQ, we swapped second and third point of first triangle. In second triangle (48,8) went to S0 once and remained in S2 once. In both cases readback identified that point. Comparison of five fields with list, both XYZ copies, and full image masks passed for 26 trials. Four extra K0 checks produced correct images.

**Meaning for ICD.** Y2 → YU changes only one vertex word from 41000000h to 41000001h. Exactly 40 pixels disappear in row 8, X=8 through X=47. One float32 step was enough. When optimizing the [viewport](../gl/hwtri.c), check horizontal edges exactly and adjacent float values after a half-pixel shift. Comparing coordinates with 0.001 pixel tolerance would miss this change. Measurement concerns chip input. We did not observe a Mesa error here.

## Prediction for previously collected traces

Model fitted on D1–G traces and checked with normal coordinates in KY/KM works as follows:

1. From 2818h **before** list, calculate record width as two XY words plus count of ones in bits 8–15. Starting at first 7FD0, divide data into three records of that width, accounting for padding.
2. Choose lexicographic minimum (Y,X) on raw int32 words. Read XYZ from beginning of chosen record.
3. Compare bit for bit with both XYZ readbacks after list.

| Trial | Width | Three Y-position words | Record from 0 | XYZ DWORD offset | Matching trials |
| --- | ---: | --- | ---: | ---: | ---: |
| D1 | 5 | 7FD10000 FFE88081 00000000 | 1 | 5 | 4/4 |
| D7 | 7 | 7FD10000 00000000 00000001 | 1 | 7 | 5/5 |
| D8 | 8 | 7FD10000 00000001 00000000 | 2 | 16 | 4/4 |
| E8 | 8 | 7FD10000 7FD63F80 7FD60000 | 0 | 0 | 4/4 |
| G | 8 | 7FD10000 7FD63F80 7FD60000 | 0 | 0 | 4/4 |

In D7 and D8, identical list gives different results according to previous format. In D1, sign bit in FFE88081h is key. Many patterns are NaNs as float32. int32 rule describes observations. Comparator implementation and rule for two negative Y values are unknown. 21 repeats cover five data layouts, not independent tests of all bits.

**Model boundary.** Across all 21 reads, 2A1Ch and 2A20h are 3F800000h and 0007FFFFh. Pair never matches predicted words 3 and 4 of record. Prediction here covers XYZ. 2A00h read alone does not prove triangle completed. Image stayed blank in these trials.

## Original HAL 6046

[TCAP and log analysis](../tools/tecra/vbhal.py) covers A–D and G–J from [document 25](25-tnl-vertexbufenable-6046.md). For ordinary lists, we reconstruct last triangle from 8000h and 4600h commands per [slot map](08-3d-registers.md). In **48/48** snapshots after these frames, 2818h, 281Ch, and XYZ, RHW, and color of selected point match. D3DBENCH read only first XYZ copy.

In eight runs, 2818h, 281Ch, and read 2Axx fields remained the same before CreateDevice, after it, and before drawing. In transitions A→B, B→C, C→D, G→H, H→I, I→J, input F5 state, command, and visible point match end of last list of previous process. An interrupted E trial was between D and G, so we omit that transition.

G34 and I34 end with command 00084681h. After slot exchanges, triangle has S0=(302,124), S1=(302,134), S2=(292,134). H and J start with same visible (302,124) and same command. In both, after 45 the value is still 00084681h. Splitting each packet into groups of five words, model predicts middle record. All five fields match: `7FD50000 FFE88081 FFC3E020 00000000 00000001`.

Two interpretations yield same result. For three new records A,B,C, B has lowest Y numerically. If 4600h exchange repeated, after A,B,C slots would contain B,C,old S2, and B would again win. We do not know whether chip actually repeats command or preserved S2 across processes. H and J do not distinguish these possibilities. 83.6% image differences cannot be attributed solely to cause based on 281Ch.

## Where geometry list ends

| Marker 45 | Nonempty segments in bytes | 234Ch after frame | 2350h after frame |
| --- | --- | --- | --- |
| G | 864 | 000D6000 | F2300000 |
| H | 512 + 64 | 0000E000 | F2400000 |
| I | 800 + 64 | 0000E000 | F2600000 |
| J | 512 + 64 | 0000E000 | F2400000 |

In all 50 snapshots, 234Ch and 2350h match length and address of **last nonempty segment**. In H and J, first ends exactly at terminator of fourth packet. Second contains eight NOPs, write to 216Ch, key at 2FFCh, and write to 2F10h, i.e. [Flip](06-new-hal-mode.md). Key comes after geometry. H separates segments without reading image. I also has split and image is correct. Start parameters of geometry segment cannot be read from J final state.

## Is there a decoder switch

Revisited Ghidra decompilation in `work/out` and `work/out6077`. Addresses refer to original modules. For 6077 we have static analysis.

- **6046, TRID9910.DLL.** P+543h bit 3 affects AGP split (B00B26F8), VB pool (B00BE62F), and data choice in DP2 (B00F2140). DP2 clears B010D134. It sets it for surfaces with descriptor at +24h when option enabled and bit 0 of DP2 flags clear. At end, with DP2 flag bit 2, lists, and active VB, code at B00F7286 moves to next descriptor and conditionally closes list and swaps surface fields. This may be source of segment boundary. Lack of per-call flag logs prevents assigning it to specific split.
- **Standard list start.** At B00BE75E, write to 2368h selects A0000h or A0001h based on P+543h bit 1. 236Ch gets 10000000h, and 234Ch value `((bytes >> 3) - 1) << 13`. In 6077, B00BF57E requires P+583h bit 1 and G+5Ch bit 6 for A0001h. We found no choice of start via VB option bit 3 in these procedures.
- **Actual model difference.** In 6077, length shift is 13 for G+06h below 6, and 10 from 6 upwards. Confirmed separately by TRID9910.DRV (including around row 4442 of C export) and TRIDICDF.DLL (rows 12695–12704, identifier via Escape 6Dh). In 6046 too, separate routine B00BD97E has exception for model 6. In 6077 DRV, 1008:11D8 combines SR09 with PCI identification. For SR09=63h and 9910h it selects **4**, for 9930h in that branch **5**, and for SR09=80h–87h **6**. Comparing number 6 directly with PCI revision 63h would give wrong list size. Changing this shift is not a T&L experiment.

## Next steps

Most decisive would be a correct fetch trace with different decoder input or chip validation documentation from [document 22](22-detecting-tnl-on-the-9910.md). Such trace must preserve segment boundaries and state before geometry is submitted. To test data source, use three distinct Y values and swap only two Y values in vertex buffer. A visible X change together with Y order and matching image would distinguish fetch from list echo. Only then can matrix influence be tested. There is no reason to resend the same descriptors to 9910.

## Reproduce analysis locally

```sh
python3 -I tools/tecra/vbtrace.py work/results/tnl/1219/{KY,KM}19.TXT
python3 -I tools/tecra/vbtrace.py work/results/tnl/1218/{K02,K03,K8A,D1A,D1B,D7A,D7B,D7Z,D8A,D8B,E8A,E8B,GA,GB}.txt
python3 -I tools/tecra/vbhal.py work/results/tnl/1219
```

Both trials were run by agent after startup fa38d873. Each took about 0.6 s and exited with code 0. SHA-256 of KY EXE is `1912b010b7f0e0db2d11d7238d385046015b9caa2307bfe7b07617c5cdae4d33`. After adding KM it is `9b3c59a7f47f8bd0ddcee30d0670cfd79203dc39b94614787195eb43a6dfbd7b`.
