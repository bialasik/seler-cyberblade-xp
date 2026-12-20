# Z16 placement, Clear, and the cost of Z reads during blending

20.12.2026 · Tecra 8200 · 9910 rev. 63h · Windows 98 SE · HAL new · [plan D0.1 and D0.4](33-d3d-plan.md)

**Decision.** Keep the allocator and 2D Clear in 16 bpp. The greatest saving came from
skipping Z reads when every pixel passes the test. This supports further [Z16 band](32-z16-bands.md)
measurements that account for CPU cost.

## Measurement

ZPLACE (local source file `tools/tecra/bench/zplace.c`) borrows an AGP buffer through
[agplist.h](../tools/tecra/bench/agplist.h). DirectDraw allocates a 1920×1920 RGB565 offscreen
surface. We carve out color, a gap, Z16, and two 64×64 textures at the end. In all series,
the color buffer started at address 0x001C0C00. The pitch of both buffers was 1280 or 2048 B. Z starts after
color plus either 0 or successive powers of two from 256 B to 4 MiB. Zero occurs twice in the series.

One sample includes running a custom list and waiting for the GPU to become idle.
CPU surface setup, list construction, and result readback are outside the measurement.
Each mode covers the entire target. The write uses LEQUAL and Z=0.5 with initial Z=1;
rejecting the same triangle starts from Z=0. Two textures produce green after modulation.
SRCALPHA/INVSRCALPHA blending is done without Z writes. Dithering is disabled.

Medians in µs across all intervals. A–F are six series of 17 measurements per resolution.
C–F also include 32 bpp Clear; E–F additionally include blending without Z testing.

| Operation | 640×480 | 1024×768 |
| --- | ---: | ---: |
| Z test and write | 2522 | 6442.5 |
| Z rejection | 759 | 1901 |
| Two textures with Z | 3548.5 | 8281 |
| Blending with Z | 2840 | 7178 |
| Color and Z Clear, 3D quad | 1667 | 4266 |
| 2D Clear, 16 bpp | 1421 | 3627 |
| 2D Clear, two pixels at a time | 1421 | 3627.5 |
| Blending without Z | 1797 | 4582 |

## Interpretation

- **Placement.** For each interval, we calculate the time reduction relative to the average of
  both 0 controls in the same series, then take the median of those percentages. At 640×480,
  a 32 KiB gap gave 2380 and 2379 µs for Z writes in A and B, both runs in the middle of the series.
  After permutation, C and D were 2524 µs each. At 1024×768, a 4 MiB gap yielded a median
  3.40% improvement for Z writes (minimum 0.48%), 1.40% with textures, and 1.74% while blending.
  3D Clear gained 5.32% at the median, but 0% in one series, and 2D is faster. Variation is visible
  even with Z testing disabled. We do not know the bank mapping. We tested one color address and selected gaps.
- **Clear.** In the original capture for marker 1, two 640×480 fills are visible with command
  0xF0010102 and 1×1 closes. [D3DBENCH](../tools/tecra/bench/d3dbench.c) measures 1.84 ms
  for an empty frame with presentation. The difference from 1.421 ms cannot be attributed to Flip
  alone, because the operating mode also changes.
- **Blending.** Only E and F, with Z and without Z respectively, measured 2840 and 1797 µs
  (−36.7%) and 7196.5 and 4582 µs (−36.3%). Color 0400 and Z FFFF in both variants.
  This gives about 3.3 ns saved per pixel under this workload. When evaluating band splitting,
  compare this budget with tracking and extra emission costs. In the game some pixels are rejected
  and textures add work, so a separate whole-frame measurement is needed.

All series passed the color and Z sample checks. In addition, ZPU at 640×480 and gap 0 checked
every pixel in all eight variants. After the tests, the agent reported crashed=0 and lost_total=0.

## Reproduction

Build the program on the Mac and send it to the test directory. Example control and series A.

```sh
make -C tools/tecra/bench check
python3 -I tools/tecra/tecractl.py put tools/tecra/bench/build/zplace.exe 'C:\TRIDTEST\ZPLACE.EXE'
python3 -I tools/tecra/tecractl.py run --timeout 35 --guard 'C:\TRIDTEST\ZPLACE.EXE' 'C:\TRIDTEST\ZPU.TXT' 6sf
python3 -I tools/tecra/tecractl.py run --timeout 35 --guard 'C:\TRIDTEST\ZPLACE.EXE' 'C:\TRIDTEST\ZP6A.TXT' 6
python3 -I tools/tecra/tecractl.py get 'C:\TRIDTEST\ZP6A.TXT' work/results/d3d/zp6A.txt
```

The first character, 6 or 1, selects 640×480 or 1024×768. A and E run in order, B has
suffix r (reverse order), C has p (permutation), and D and F have pr. The current version
runs eight variants in each series. Option s limits the trial to gap 0; f checks the full image.
Local results are in work/results/d3d.

```sh
python3 -I tools/tecra/zplace.py work/results/d3d/zp[16][A-F].txt
python3 -I tools/tecra/zplace.py work/results/d3d/zp[16][EF].txt
python3 -I tools/tecra/capdec.py work/results/cap-d3d.bin --dump 1 --n 25
```
