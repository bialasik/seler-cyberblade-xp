# What 9910 does with a vertex-buffer descriptor

**We did not confirm hardware T&L.** With both 7FDx-family descriptors, the card showed words from the list itself in coordinate fields. Changing positions in vertex buffer had no effect. This applies to tested mode, without a conclusion about silicon design.

18.12.2026 · Tecra 8200 · Win98 SE · DirectDraw 7 confirmed 1023:9910 rev. 63h.
HAL 6046, new mode, G+56h bit 18 set. Offscreen 64×64 RGB565 surface, pitch 128 B. No driver, Windows registry, or clock changes.

## Why we changed K2 control

[Plan 23](23-black-box-tnl-test-plan.md) assumed a single vertex could be sent twice after a triangle. This proved wrong. In first session (`fa61078f`, K01), every first F5 list produced blank background. Repeating it produced 359, 520, and 616 pixels, respectively 07FFh, F81Fh, and FFE0h. 281Ch stayed 00088081h. 2A00–2A08 showed FFC3E020h three times, while 2A1C and 2A20 contained exactly input X and Y.

This can be predicted word-for-word. After subtracting first header, two lists of 8 DWORDs leave 15 words. Split into three records of five, middle is `F5 F5 F5 X Y`. First two words are padding from first list, third starts next. DMA completion and valid format in 2818h do not guarantee primitive completion.

For F7, 15 words remained after two lists, out of 21 needed by this model. At next synchronization, 200 ms timeout was exceeded, 2370h = 0, 2800h = 842A8ACEh. Session was stopped without 7FDx. Program returned after 8.5 s. State readback alone does not determine cause of stall. **Do not repeat K2 with a single record after triangle command.**

## Control after restart

In second session (`fa517ffd`), [VBTRACE v2](../tools/tecra/bench/vbtrace.c) uses only full control triangles. Before each trial, 32 words of chosen format, check 2818h, clear target to 1234h, and read entire background. Then fetch state, submit list, and read back again. Probe checks list and VB words after execution. File is written after unlocking. Trial identifier is at file start, before lock.

| Control | Result |
| --- | --- |
| K0 → K1 → K0 | 820 → 1368 → 820 pixels, exactly 1132 differences after doubling X |
| K2, F5 and F7 | two repeats of each of three positions, 12/12 matching images and XYZ |
| K8, FFC3FC20h | 820 pixels, image identical to K0 |

K2 uses XY and Z from plan as first vertex. Other two are shifted by (8,0) and (0,8). Each triangle has 36 pixels. 2A00 and 2A40 readbacks correspond here to first vertex. We do not assume same vertex index for other geometry.

## Change in trial length

Instead of leaving a partial primitive in direct model, choose index count to match preceding format. Count words from 7FD0 starting at zero. For all trials after descriptor come FFE88081h, VB data format, repeats 0,1,2, and 7FD04210h. Padding after terminator is FFC3E020h. VB address F2610000h resulted from current AGP buffer F2600000h + 10000h. Addressing and maps are described in [document 20](20-7fd5-and-vertex-buffer-6077.md).

| Trial | Descriptor, step | Format before list | Index triples | DWORDs after state, with padding | XYZ in 2A00 and 2A40 |
| --- | --- | --- | ---: | ---: | --- |
| D1 | short 20 B | F5 | 2 | 15 + 1 | 7FD50000 FFE88081 FFC3E020 |
| D7 | short 20 B | F7 | 4 | 21 + 3 | FFC3E020 00000000 00000001 |
| D8 | short 20 B | F8 | 4 | 21 + 3 | 00000002 00000000 00000001 |
| E8 | extended 20 B | F8 | 1 | 24 + 0 | 7FD02C0B 7FD10000 7FD2F261 |
| G | extended 32 B | F8 | 1 | 24 + 0 | 7FD04411 7FD10000 7FD2F261 |

**D7 → D8 → D7.** Tested list and VB are byte-identical. With F7 readback matches words 7–9 and UV 12–13. 2818h remains 0003E020h. With F8 readback matches words 16–18 and UV 22–23. Both UV fields now contain padding words FFC3E020h, while 2818h remains 0003FC20h. Returning to F7 restores XYZ, UV, and format. This does not isolate format bit alone. D8 also runs K8 control before K2, and initial state shows differences including old UV values. Model explains word positions. [Later KY and KM controls](26-tnl-vertex-selection.md) indicate upper vertex, left on tie. For 21 D1–G trials, choosing minimum (Y,X) on raw signed words predicts both XYZ copies.

**E8 and G.** In both variants, 7FD50200h and 12 words of 7FD6 encode hypothetical viewport (1,1,1,0,0,0). Changing step, map, data, and format from 20 to 32 B changes only X in 2A00 and 2A40 among 48 readback words per trial. In both cases X corresponds to entire 7FD0, Y and Z contain 7FD1 and 7FD2 with address halves. 2A0C shows 7FD60000h. We do not treat all remaining fields as copies of input.

## Trace of two alternating field sets

After returning from D8 to D7, 11 of 48 final state words differed from first D7. Fields omitted by format may survive several draws and even process exit.

In K03 after Gb, we compared 2A24h, 2A0Ch, 2A10h in that order. Across first nine F5 triangles, results alternated each triangle.

| Position, starting at 1 | 2A24 | 2A0C | 2A10 | Match to F8 input |
| --- | --- | --- | --- | --- |
| 1, 3, 5, 7, 9 | 7FD50200 | 7FD60000 | 7FD63F80 | words 5–7 of extended descriptor |
| 2, 4, 6, 8 | 00000000 | 3F000000 | 3F000000 | specular and UV from last K8 control |

After switching to F7, UV fields immediately became (1/4,3/4) and remained fixed. 2A24 still alternated between zero and 7FD50200h. In D8b, E8b, Gb series after A and B trials, after two consecutive F5 draws, same three fields matched words 5–7 of current descriptor exactly. In D8b these were 7FD50000, FFE88081, FFC3E020. This is additional evidence descriptor reaches vertex fields. Alternation fits two sets of latches; physical organization unknown. Further trials should populate omitted fields with two consecutive complete primitives and compare results at same draw-count parity.

## A–B–A trial and verdict

Each of five variants ran as separate series within one reservation. Only middle trial shifted first three vertices by (+8,+4). Capture confirms exactly six DWORDs changed in VB, original VB restored, and list identical. **In every series, all 48 state words before, all 48 after, and all 4096 pixels were identical among A, B, and repeated A.** Before trial XYZ was (40,28,1/2), afterward it changed as in table. This rules out simple persistence of previous K2 vertex in these fields.

Second session: 14 runs, 115 valid control images, and 21 lists with 7FDx. Each of these 21 lists left 4096 background pixels. Final K03 repeated K02 correctly.

| Question | Session status |
| --- | --- |
| Parser | Strong evidence 7FDx is interpreted as direct data in this engine state |
| VB fetch | No visible XY dependence. Bus traffic not measured. B2–B4 omitted after negative B1 |
| Viewport and W | No working 7FDx input, so V and W not run |
| Matrix | No confirmed constants input on 9910 |
| Lighting | No confirmed normals and lights input |
| Physical T&L presence | Unresolved |

**Update 19.12.2026.** [Document 25](25-tnl-vertexbufenable-6046.md) contains captured 7FDx emission by 6046. First frame was corrupted. Second bypassed this path and rendered correctly.

**Next decisive measurement** requires a trace of correct drawing through original HAL with `VertexBufEnable` active. Check bit 3 in P+543h for 6046, actual presence of 7FD0–2 in list and AGP addresses, state at initialization and first command. Archived `work/tl/VB0C.txt` has `active=0`. Three local TCAP dumps `cap-d3d.bin`, `cap-d2.bin`, `cap-g1.bin` contain no 7FD0–2 sequence. Frame time with option enabled alone does not prove fetch. This session did not toggle option. It changes AGP split and requires separate procedure from [document 10](10-handover.md). Until a new trace, this trial variant is closed.

## Verification without hardware

Logs are local in `work/results/tnl/1218/`. One text file contains all list captures, sync fields, state, and lossless RLE images. Sync words in export are reconstructed from value and copy count. K01 is from first version and excluded from v2 analysis. SHA-256 of tested v2 EXE is `8c9f7b2c192ac0bd984e4663219597c5afffdc7afad43e4fd7b5eb21dc3b7564`.

```sh
make -C tools/tecra/bench build/vbtrace.exe
python3 -I tools/tecra/vbtrace.py --export work/results/tnl/1218/{K02,K03,K8A,D1A,D1B,D7A,D7B,D7Z,D8A,D8B,E8A,E8B,GA,GB}.txt
```

[Analyzer](../tools/tecra/vbtrace.py) creates directory per file and subdirectory per list. In A and B trials, reference is expected image after successful fetch. Probe exit code 0 means completion and controls passed. Code 10 means stall, 11 image mismatch, 12 format, 13 background, 14 list or VB memory, 15 device identification, 16 XYZ, 17 packet size. Stop trials after an error.
