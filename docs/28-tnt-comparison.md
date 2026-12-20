# Quake 3 on Tecra versus Riva TNT and TNT2 cards: estimate from online benchmarks

19.12.2026 · Estimate from published benchmarks, no measurements on NVIDIA cards.
Reference: our `demo001` results in [docs/09](09-opengl-performance-16bpp.md)
and [docs/10](10-handover.md).

**At 1024×768×16, CyberBlade XP with our ICD (27.3–27.9 fps) is at the level of Riva TNT or TNT2 M64. It trails ordinary TNT2 by about 25–35%. The 35 fps target from [docs/09](09-opengl-performance-16bpp.md) roughly corresponds to TNT2. At 640×480×16, TNT2 cards would reach the CPU limit on Tecra (about 62–75 fps). Our 57.0 fps with `lazyfinish=1` is limited by CPU cost in the ICD, not the chip.**

## Assumptions

- Other hardware unchanged: Pentium III-M 847 MHz, i815EM, AGP 4× (TNT only 2×).
- Settings as in our measurements: `demo001` from Quake 3 Demo 1.11, 16 bpp,
  `r_picmip 1`, `GL_LINEAR_MIPMAP_NEAREST`, lightmaps, all effects.
- 16 MB card memory is enough. Image with Z buffer at 1024×768×16 takes
  about 4.5 MB; rest remains for `demo001` textures at `picmip 1`.

## Results

| Card | 1024×768×16 | 640×480×16 |
| --- | ---: | ---: |
| Riva TNT (90/110 MHz, 128 bit) | about 25–28 | about 55–62 |
| TNT2 M64 (125/143, 64 bit) | about 28–32 | about 58–66 |
| TNT2 (125/150, 128 bit) | about 35–40 | about 62–72 |
| TNT2 Ultra (150/183, 128 bit) | about 42–49 | about 65–75 |
| **CyberBlade XP, our ICD (measurement)** | **27.3–27.9** (`flip=1`, `lazyfinish=1`, `frontsort` for 27.9) | **48.9** (default), **57.0** (`lazyfinish=1`) |

Confidence: order of magnitude (probable). Accuracy about ±15% at 1024×768 and ±10–15% at 640×480. Least certain is Riva TNT result (one forum post) and NVIDIA driver CPU cost on PIII-M 847.

## Source data

### Tom's Hardware, “32 Graphic Card Meltdown – Part Two” (1999)

Quake 3 Test v1.08, `q3demo2`. 16 bpp under “Normal,” 32 bpp under “High Quality.” Values read from GIF charts and manually checked for 1024×768×16. Current site pages do not describe test computer (CPU unknown). Card names as shown in charts.

| Card | 640×480×16 | 1024×768×16 | 1600×1200×16 | 640×480×32 | 1024×768×32 | 1600×1200×32 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Hercules TNT2 Ultra | 71.0 | 63.9 | 30.4 | 69.5 | 43.5 | 20.2 |
| Guillemont MaxiGamer Xentor32 | 71.7 | 63.8 | 30.5 | 69.2 | 42.4 | 18.0 |
| Creative Labs TNT2 Ultra | 71.9 | 60.1 | 27.0 | 66.3 | 38.2 | 16.1 |
| Leadtek Winfast S320 II Ultra | 71.4 | 56.6 | 26.5 | 67.5 | 38.3 | 16.3 |
| Hercules TNT2 | 71.1 | 58.3 | 25.2 | 67.0 | 35.8 | – |
| Creative Labs TNT2 | 71.2 | 52.7 | 22.1 | 62.7 | 30.5 | 12.9 |
| ASUS AGP-V3800/32M | 63.2 | 49.6 | 24.5 | 57.8 | 34.5 | 15.4 |
| ELSA Erazor III | 71.3 | 51.6 | 21.4 | 62.0 | 28.6 | 12.3 |
| ASUS AGP-V3800 Magic (M64) | 69.4 | 41.1 | 14.6 | 49.3 | 20.5 | 6.7 |
| Voodoo3 3000 (for comparison) | 74.1 | 42.4 | 19.0 | – | – | – |
| Matrox G400 MAX (for comparison) | 45.9 | 43.9 | 30.8 | 44.5 | 35.5 | 17.2 |

At 640×480×16 nearly all cards get 70–72 fps. This is the Tom's test system CPU limit. At 1024×768, fill rate determines the result. M64 gets 78% of Creative TNT2 result there, and 81% on Athlon 750 at Vogons.

### Other sources

| Card | Settings | Computer | fps | Source |
| --- | --- | --- | ---: | --- |
| Riva TNT 16 MB | 1024×768×16 / ×32 | PIII-S 1.26 GHz | 22.4 / 13.4 | VOGONS forum (one post) |
| TNT2 M64 (125/143) | 1024×768×16, High, trilinear, `timedemo 1` | Athlon 750, Win98 SE | 24.6–25.8 | Vogons Wiki, Athlon 750 |
| TNT2 M64 | same, ×32 | same | 12.9–13.2 | same |
| TNT2 ASUS V3800 (125/150) | 1024×768×16, High, trilinear | same | 29.7–31.8 | Vogons Wiki, Athlon 750 |
| TNT2 ASUS V3800 | same, ×32 | same | 22.3–23.4 | same |
| TNT2 M64 | 1024×768×16, High, trilinear | P4 2.66 GHz, WinXP | 27.5 | Vogons Wiki, 3dfx Benchmarks |
| TNT2 Ultra (V770) | same | same | 39.4 | same |
| Viper V770 Ultra | “Normal”, `demo001` v1.11, 640×480×16 / 800×600×16 / 1024×768×16 | P3 1400 | 108.0 / 82.3 / 47.6 | thandor.net |

We do not use Vogons Wiki results at 640×480 (“default settings”: TNT2 57–66, M64 36–39). Their ratios to 1024×768 suggest 32 bpp with trilinear filtering.

## Conversion

### 1024×768

- CPU matters little here. M64 gets 24.6–25.8 fps on Athlon 750 and 27.5 on P4 2.66 GHz. We transfer Athlon 750 results almost 1:1 (probable).
- Vogons Wiki tests use “High,” trilinear filtering, and `picmip 0`. Our settings are lighter. Conversion factor about ×1.2 from TNT2 Ultra: 47.6 fps in “Normal” versus 39.4 in “High,” on different computers.
- In Tom's results, `q3demo2` is lighter than `demo001`. TNT2 Ultra in “Normal” gets 60–64 fps in Tom's, 47.6 on `demo001`, giving conversion factor about 1.3. Comparison of Tom's and Vogons Wiki 1024×768×32 results gives about 1.5. Ranges in results table include both conversions.
- Both methods give matching ranges. Tom's data narrowed M64 estimate from 29–33 to 28–32 fps and TNT2 from 35–38 to 35–40.

### 640×480

- TNT2 cards approach CPU limit. TNT has no hardware T&L, so NVIDIA driver also transforms vertices on CPU.
- CPU limit on Tecra: game with Mesa core and no rendering 77.7 fps (null mode, [docs/07](07-opengl.md)). NVIDIA driver submission cost adds to this (unknown), hence TNT2 Ultra range 65–75 fps.
- Check: TNT2 Ultra with P3 1400 gets 108 fps. Scaled to 847 MHz, about 65 fps. This is a lower bound because at 1400 MHz fill rate already limits some time.
- M64 and TNT are partly fill-limited. 1024×768 result times pixel ratio 2.56 gives about 75 fps for M64. Some chip work (triangle setup, state) cannot be scaled by pixels, so estimate 58–66 fps.

## Project conclusions

- 1024×768: our result is limited by chip fill ([docs/09](09-opengl-performance-16bpp.md)). TNT2 level is about 35–40 fps.
- 640×480: per [docs/09](09-opengl-performance-16bpp.md), CPU-only work with our ICD (`nokick=1`) gives about 59.6 fps, null mode 77.7. ICD hardware path costs about 4 ms CPU per frame. To reach TNT2, this cost must be reduced (see [docs/16](16-tnt-geometry-submission.md)).

## Sources

- [Tom's Hardware: 32 Graphic Card Meltdown – Part Two, Quake 3 640×480×16](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-19.html)
  (following pages [-20](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-20.html) 1024×768×16,
  [-21](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-21.html) 1600×1200×16,
  [-22](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-22.html) 640×480×32,
  [-23](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-23.html) 1024×768×32,
  [-24](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-24.html) 1600×1200×32)
- [Vogons Wiki: Athlon 750 Benchmarks](https://www.vogonswiki.com/index.php/Athlon_750_Benchmarks)
- [Vogons Wiki: 3dfx Benchmarks](https://www.vogonswiki.com/index.php/3dfx_Benchmarks)
- [thandor.net: Quake 3 benchmark](https://thandor.net/benchmark/17)
- [VOGONS: Quake III Arena Benchmark Thread](http://www.vogons.org/viewtopic.php?p=755012)
  (Riva TNT, one post)
