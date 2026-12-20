# CyberBlade XP 9910: what HAL 6046 really sends with VertexBufEnable

19.12.2026 · Tecra 8200 · Win98 SE · Direct3D 7 · 640×480 RGB565

**Original HAL 6046 sent four 7FDx packets in the first frame of small DrawPrimitive calls. The image was corrupted.** The second frame, with vertices already in the list, looked correct. We did not confirm working fetch through 7FDx or hardware T&L.

[Input-state analysis and KY/KM controls](26-tnl-vertex-selection.md) explains visible-point selection. In H and J, after the frame 234Ch and 2350h describe the last 64 B from Flip. Geometry was in preceding segment.

## Method

After [direct trials](24-tnl-measurements-9910.md), we check whether original HAL sends 7FD0–7FD5 descriptor to card. Capturing command words is enough to investigate, without writing new MMIO values.

[D3DBENCH](../tools/tecra/bench/d3dbench.c) with [vbbench.h](../tools/tecra/bench/vbbench.h) saves list contents from Clear through frame end. Every configuration uses same FVF 1C4h, i.e. pretransformed screen-space XYZRHW, two colors, and UV pair. One record is 32 B. Application measures two frames of each variant. In second frame it reads back buffer and compares its FNV sum to corresponding RAM variant. These are not performance measurements.

| First / second frame markers | Data |
| --- | --- |
| 45 / 35 | DrawPrimitive from RAM |
| 46 / 36 | DrawIndexedPrimitive from RAM |
| 40 / 30 | VB written each frame |
| 41 / 31 | VB pre-filled |
| 42 / 32 | VB changed between frames |
| 43 / 33 | indices, VB pre-filled |
| 44 / 34 | indices, VB written each frame |

Probe reads state before and after CreateDevice, after initialization, and after first frame of each variant. Fields have different meanings in snapshots:

- `active` is bit 3 in P+543h. 6046 library reads option at initialization.
- `lists` is B010D0F4 value. At zero HAL uses MMIO.
- `fetch` is B010D134 snapshot. Per DrawPrimitives2 decompilation (B00F2140), it zeros this field and may set it again for surfaces with nonzero descriptor at +24h. Snapshot after synchronization also includes later calls. It does not prove 7FDx use.
- `DD0` and `DD1`, from version used in measurement C, show capability word and buffer-table pointer from P+FCh and P+1E0h, stride 1CCh. In DRV 6046 publication requires bit 3 in P+543h and bit 18 clear in G+56h. In DLL B00B337E, dedicated-area selection also depends on surface flags 00800000h and 00010000h and available space.

## Large batches

Variants vb0 and vb1 make 20 calls of 100 triangles per frame. Register value was absent before each trial. For vb1 program set it during initialization, removed it, and checked it was absent before drawing. AGP split may have remained changed after program exit.

| Capture | Mode | active | List count × size | First VB pool GPU address |
| --- | --- | ---: | --- | --- |
| V19A | new | 0 | 4 × 3072 KiB | 0 |
| V19B | new | 1 | 3 × 960 KiB | F23C0000h |
| V19C | measure | 0 | 4 × 3072 KiB | 0 |
| V19D | measure | 1 | 3 × 2048 KiB | F2800000h |

**All four captures have identical contents in all 14 command streams** after excluding metadata containing buffer addresses. Without indices each frame has 2000 commands with three vertices. With indices, 1000 with three and 1000 with one. No 7FD0. Second-frame sums are 99C98D78h and 17037D87h respectively without and with indices.

In V19C → V19D, P+543h changes from 07h to 0Fh, DD0 from 006272D8h/0 to 00E272D8h/035F6408h. Table was published. First VB Lock in V19D returns 834A67E4h, while dedicated pool start has linear address CFBCB000h. Address alone does not rule out another mapping. In V19D after RAM frames `fetch` is 1, after VB frames it is 0. Neither readback replaces list analysis.

## Breakthrough with small batches

`sb0` and `sb1` make four calls per frame, two triangles each. Total scene size and grouping also change, so we do not infer a vertex-count threshold. V19G and V19H read back second frame; V19I and V19J both frames. Earlier V19E was interrupted during check because timeout also covered CPU image readback. In V19I, readback alone took about 230 ms. Test now checks time after return from function, subtracting this loop. It will not interrupt a blocked HAL.

**Enabling option changed only one of 14 streams, V19G → V19H.** Marker 45, first frame DrawPrimitive from RAM. First 68 and last 16 words are shared. Middle shrank from 132 to 60 DWORDs. V19I and V19J repeated same streams for markers 45 and 35 despite extra readback. Values below come from command capture, zero-based indices.

| Start in 45 | GPU address from 7FD1 and 7FD2 | Pool offset |
| ---: | --- | ---: |
| 68 | F2800000h | 0 |
| 83 | F28000C0h | 192 B |
| 98 | F2800180h | 384 B |
| 113 | F2800240h | 576 B |

First packet is 15 DWORDs.

```text
7FD0440B 7FD10000 7FD2F280 7FD33210 7FD40004 7FD50000
FFE88081 FFC3E020 00000000 00000001 00000002 00000003
00000004 00000005 7FD04210
```

Subsequent packets change only address. Step is 32 B, five selected fields with map 43210h, six indices 0 through 5. Address spacing matches 6 × 32 B. Observation fits copying small DrawPrimitive data to internal buffer. Which component performs copy is undetermined. API function name alone does not specify DP2 data path.

## Image settles it

| Capture, marker | Path | Image FNV sum | Pixel (0,0) | XYZ after first frame |
| --- | --- | --- | --- | --- |
| I, 45 | direct | 8AADB8A4 | 2188 | 43BA0000 435A0000 3D8F5C29 |
| I, 35 | direct | 8AADB8A4 | 2188 | no snapshot |
| J, 45 | four 7FDx packets | 82BE9068 | 07FF | 7FD50000 FFE88081 FFC3E020 |
| J, 35 | direct | 8AADB8A4 | 2188 | no snapshot |

In I, both frames are identical, 440 pixels differ from background. In J, probe read each frame before Flip and RAM comparison found **256 705 differences in 307 200 pixels (83.6%)**. Comparison is within J; J35 agreement with I35 follows from sum and identical list. In historical J, `bg` means corner color and `pixels=194301` means count of pixels unlike corner. The corner itself is corrupted. In source fields are now named `corner` and `unlike_corner`. After detecting difference, program exited with code 1, HRESULT 0. It did not continue to other variants.

In J after 45, 281Ch readback is still 00084681h as before drawing. 2A00–2A08 contain words 5–7 of packet, and 2A1C and 2A20 indices 0 and 1. This is exactly five consecutive words from position 5, per F5. Same layout occurred in H. In control I command changes to 00088081h, and XYZ matches last triangle (372,218,0,07). In J, successive 15-word packets match length of three direct records of five fields each. Result strengthens model in document 24. Conclusion no longer relies solely on how custom probe built list.

## Limits of conclusion

- Confirmed 7FDx emission by 6046 and incorrect rendering in this specific case on 9910 rev. 63h. Working fetch was not confirmed. Bus traffic was not examined.
- Earlier timing comparison with option enabled does not show which frames contained 7FDx. A test checking only second or last frame could miss first-frame corruption. We do not automatically attribute old stalls to same mechanism.
- Do not use 7FDx in ICD. No basis to try viewport, matrix, or lighting through it in this state. Tested data was already transformed. Physical presence of T&L remains unresolved.
- Next question is parser input. It would be enough to compare state before first frame in a correct 7FDx trace, if one is found. 2818h, 281Ch, and first command position relative to descriptor are especially relevant. Do not blindly change MMIO bits.

## Reproducibility

Logs and raw TCAP in `work/results/tnl/1219`. EXE version for I and J has SHA-256
`a17f0b66207112fd6a9237d655b57eb9ea930383877e4ff8792e3c692b471f8d`.
[Decoder](../tools/tecra/capdec.py) recognizes observed short 6046 variant as `vbtri`. This names emitter record; it does not assume card decoded it correctly.

```sh
python3 -I tools/tecra/capdec.py work/results/tnl/1219/V19J.BIN --dump 45
python3 -I tools/tecra/capdec.py work/results/tnl/1219/V19J.BIN --dump 35
```

## Machine state after measurements

After J test, independent `vbcheck` read before and after restart returned ERROR_FILE_NOT_FOUND for VertexBufEnable. Restored HAL.INI matches backup byte for byte. Agent after restart fa38d873 showed new mode, and VBTRACE K8 produced correct K0 → K8 → K0. GLBENCH k used CyberBlade XP (tridgl), exited with code 0. TRIDGL.LOG from that process confirms four 3072 KiB buffers, free mask 0Ch, ICD segments F2600000h and F2900000h, and 121 launches without timeout. Installed DLLs and clocks were not changed.
