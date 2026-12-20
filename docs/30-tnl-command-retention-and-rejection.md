# 9910 remembers the triangle command: identifying geometry rejection

19.12.2026 · Tecra 8200 · 1023:9910 rev. 63h · Win98 SE · HAL 6046 new

**The card processes successive vertex records according to the previous command.** After a 4600h exchange it can use a point from the previous list. This explains how descriptor words can cause drawing without a new triangle command. We also identified an early-rejection signal and Z and RHW increments. These relate to triangle setup in screen space. We have not confirmed matrix transformation or lighting calculations.

## 1. One list produces three images

[Document 26](26-tnl-vertex-selection.md) left two possibilities. 15 words may produce one triangle or three one-point exchanges. In KS we prepared three states. Each time the probe ends the list, waits for idle, sends a separate 32-word F5-format list, clears the image on CPU, and checks the background. The next list contains 24 words of target state, format, and **15 data words without a triangle command**. All 40 DWORDs are identical in all six U trials.

Setup points are A=(8,8), B=(24,8), C=(8,24), D=(24,24). New points are P=(40,36), Q=(56,36), R=(40,52). All have Z=¼, RHW=1, and green color. Index S2 means slot in the [point exchange model](08-3d-registers.md).

| Setup | 281Ch before U | Expected triangles from U | XY after U | Pixels |
| --- | --- | --- | --- | ---: |
| P3, full ABC | 00088081 | PQR | (40,36) | 136 |
| PL, ABC and D exchange | 00084681 | DPC, PQC, QRC | (8,24) | 526 |
| PR, ACB and D exchange | 00084681 | DPB, PQB, QRB | (24,8) | 544 |

Before clearing, PL and PR produce the same square, same visible point (24,8), and same command. They differ in B/C order. After shared list, UL and UR have **610 different pixels**. Every U trial matches all 4096 pixels both with separate R trial using explicit commands and with CPU calculations. Repeating in reverse order gave same results. In KQ, continuation also worked for three F8 records without format in tested list, after synchronizing F8.

**Conclusion for H and J from [6046 measurement](25-tnl-vertexbufenable-6046.md).** With inherited 00084681h and F5, direct model gives 12 exchanges for 60 words of four descriptors. The old S2 still counts after first exchange. KS confirms the mechanism for ordinary coordinates across lists. It does not prove S2 persists through D3D device destruction, decode of every 7FDx word, or number of triangles run in J. We did not resend the corrupted frame.

**Update.** [Document 31](31-triangle-command-continuation.md) describes the implemented `cmdreuse` option in ICD measurements and `vbtrace.py --setup` analysis.

**Possibility for ICD.** In a long run with unchanged F5 command, skipping subsequent identical headers can be investigated. For full triangles this is 16 → 15 DWORDs; for subsequent 4600h exchanges, 6 → 5 DWORDs per triangle before alignment. These are stream savings; FPS was not measured. Before use, checks are needed for textures, format changes, list boundaries, and context switches. The first command after owner change must be sent explicitly. ICD was not changed.

## 2. What the chip calculates from position and RHW

In KQ each F8 point has separate Z, RHW, diffuse alpha, specular, and UV. Selected point is in middle of stream. We changed only its RHW in order 1 → ½ → 2 → 1. For visible triangles, both copies show all eight fields of selected record bit for bit. Green mask stays identical, 820 pixels. However, words outside vertex copies change too.

KG checks formulas derived from KQ. For triangles with upper-left point A and only lower point C, we observe increments along edge AC. Textures, Z test, and Z write are disabled in this test.

| Field | Model for tested geometry |
| --- | --- |
| 2A90h and 2A98h | float32 close to (RHW_C − RHW_A) / (Y_C − Y_A) |
| 2A94h | signed int32 close to 2³⁰ × (Z_C − Z_A) / (Y_C − Y_A) |

Starting point G0 is A=(8,8), B=(40,8), C=(8,40). RHW values are ½, ¾, 1, and Z values are ½, ⅜, ¾.

| Change from G0 | 2A90h and 2A98h as float | 2A94h hex |
| --- | ---: | --- |
| G0 | 1/64 | 00800000 |
| GC, RHW_C=¼ | −1/128 | 00800000 |
| GB, RHW_B=1½ | 1/64 | 00800000 |
| ZC, Z_C=¼ | 1/64 | FF800000 |
| ZB, Z_B=⅛ | 1/64 | 00800000 |
| GY, height 16 | 1/32 | 01000000 |
| GX, width 16 | 1/64 | 00800000 |
| GS, X_C=24 | 1/64 | 00800000 |

In GS, RHW derivative along Y at fixed X would be 3/256. Readback 1/64 agrees with increment along edge. In TB with three different Y values we got −1/64 and FF800000h. Meaning of the two separate fields with same result remains open. Verifier allows relative error 2×10⁻⁷ for RHW and one unit for encoded Z value across the series.

## 3. A blank frame can arise at different stages

In KT and KN we compare exactly the same 24 DWORDs for three F8 points. Upper-left point is X=24.25 px, Y=20.5 px, Z=⅛, RHW=2, color 4300FF00h. Other points are offset by 32 pixels in X or Y. In TX only right scissor edge changes to 16; in TY bottom edge to 16. NM zeros color mask. NF enables alpha test with NEVER.

| Trial | Green pixels | 2A28h and 2A68h after mask 21h | 2A20h and 2A60h |
| --- | ---: | --- | --- |
| TV, full target | 496 | 00 | 4300FF00 |
| NM, color mask 0 | 0 | 00 | 4300FF00 |
| NF, alpha NEVER | 0 | 00 | 4300FF00 |
| TX, clipped in X | 0 | 21 | 00CA0000 |
| TY, clipped in Y | 0 | 01 | 00AC0000 |

**Bit 0 is a candidate early-rejection signal.** Bit 5 distinguishes X clipping from Y in these trials. A flattened triangle in KQ also gives 01h. Other bits change even between repeats. There is no basis to treat the whole register as a result code or assign universal semantics to bits for other GPU states.

After clipping, 2A20h result matches formula `(ceil(t) << 19) + frac(t) × 2¹⁹` for tested positive t. In TX this is X=24.25, in TY Y=20.5. KG also agreed for 72, 72¼, and 72¾. We do not extrapolate formula to NaN or negative values.

**KT separates fresh and stale fields.** After TA → TX → TB → TX → TA → TX, each TX shows new XYZ and UV. In 2A1Ch, ½ remains in turn instead of 2; in 2A24h previous specular remains. Likewise RHW and Z increments change sign according to previous visible triangle. After TV → TY, RHW=2 remains. In KG after OX, 2AA0h and 2AA4h also changed, so we do not include them in the rule for 2A88h–2A9Ch.

## 4. Return to 7FDx

In 21 earlier [D1–G trials](24-tnl-measurements-9910.md), state 2A88h–2A9Ch and 2A1Ch did not change from pre-trial readout. 2A20h was always 0007FFFFh. Bit 0 was set in every read. D1 produced 21h four times; D7/D8/E8/G together produced 01h 17 times. Result fits early-rejection path. Blank images therefore have another explanation besides no-fetch hypothesis. After rejection, do not infer RHW sent by list from 2A1Ch. D3DBENCH in H and J did not read 2A28h, so we do not assign them same flags.

Across 251 VBTRACE v2 snapshots from files below, there were 209 visible images with mask 00h, four blank with 00h (NM and NF), and 38 blank with bit 0. This is a set of repeats and controls on one card.

**Next test for new T&L input.** Alternate two different initial states as in TA and TB. Compare XYZ, both fields after mask 21h, increments, and pixels. A variant moving point C vertically should change increments in a known ratio with fixed Z and RHW. To test matrix hypothesis, need an effect mixing axes with fixed input data and exclusion of CPU calculations. An increment alone is a result of rasterization setup. Lack of matrix input and normals remains the main limitation.

## Reproduction

[VBTRACE](../tools/tecra/bench/vbtrace.c) and [analyzer](../tools/tecra/vbtrace.py). New logs KS, KQ, KG, KT, KN contain 85 samples including controls. Each of five runs ended with K0 at 820 pixels and code 0 on agent startup fa799763. Probe ran offscreen on 64×64 RGB565 target. Windows registry, clocks, and driver were not changed. After series agent was still responsive with same startup ID, `crashed=0`, and `lost_total=0`. It reported very little free physical memory (8 and 4 KiB before trials, 0 KiB in final snapshot). We do not use times from this session to assess performance.

```sh
python3 -I tools/tecra/vbtrace.py work/results/tnl/1219/{KS19A,KQ19A,KG19A,KT19A,KN19A,KY19,KM19}.TXT
python3 -I tools/tecra/vbtrace.py work/results/tnl/1218/{K02,K03,K8A,D1A,D1B,D7A,D7B,D7Z,D8A,D8B,E8A,E8B,GA,GB}.txt
```

The script reproduces coverage on CPU for new controls. `--export` writes images, states, and lists next to logs. SHA-256 prefixes of successive EXE versions in trial order are `52869965bcbbc6cb`, `7bf411f6bd35073a`, `1f0a2ae3077e0f56`, `7731312d96cbcee6`, `4feb7e16a60b9ee1`.
