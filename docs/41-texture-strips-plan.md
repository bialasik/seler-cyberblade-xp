# Plan: textures running across the screen (`texstrip`)

23 Dec 2026 · stages 0–4 done, 0–3.4% in games, up to 2.6× in full-screen effects; level 1 on by default · baseline measurements in [40](40-pipelines-and-memory-bus.md), section 3 · [Polish version](../docs-pl/41-plan-pasy-tekstur.md)

**Goal.** Draw large triangles whose texture runs across the screen rows in vertical strips, so the texture cache does not refetch the texture on every row. In a synthetic test this cuts the time from 21.8–45.4 ms to 11.3–21.2 ms per 1024×768 screen. Games draw few such triangles and gain little; effect demos gain a lot (stage 4).

## What we already know

| Fact | Numbers | Certainty |
| --- | --- | --- |
| Gain per pixel (two textures, 256×256 base, 64 px strips) | 15°: 10.8 ns, 30°: 19.7, 45°: 21.0, 60°: 26.7, 75°: 30.7, 90°: 41.3 | certain |
| Cost of strips where they do not help (0°) | 0.86 ms for 15 extra edges of 768 rows, about 75 ns per edge row | certain |
| Limit at 90° | two units: 64 texture rows per strip fit, 96 do not; one unit: 128 fit | certain |
| Limit at 45° | lower: 32 px strip (23 rows) 15.8 ms, 64 px (45 rows) 20.1 ms, 96 px 25.7 ms | certain |
| Color | no differences at 0° and 90°, up to 2/31 on noise at other angles | certain |
| Z buffer with strips | one texture: unchanged; two: isolated pixels, up to 0.04% of the screen (stage 0) | certain |
| Perspective | strips work, gains in stage 0 | certain |
| Blending, narrow triangles | measured in stage 1 | certain |

Estimated break-even: at about 20 ns per pixel, 2% of a 40 ms frame (0.8 ms) is 40,000 pixels, so such triangles must cover 5% of a 1024×768 screen on average.

Games may gain less than the test for two reasons. Walls usually have upright textures. On a distant floor the mip level is chosen by the larger gradient (into the distance), so the horizontal step is below 1 texel per pixel.

## Stage 0. Do strips leave the Z buffer intact? (done 22 Dec 2026)

**Result.** With one texture, strips do not change a single bit of the Z buffer. With two textures, isolated pixels get a wrong Z because of a chip defect that also shows without strips. Strips make it more frequent.

The question: if the scissor changes Z, a second pass over the same geometry, drawn without strips with an EQUAL or LEQUAL test, leaves holes. Quake 3 draws dynamic lights this way ([09](09-opengl-performance-16bpp.md)). `TEXCACHE` draws seven 1024×768 scenes (wall, floors, ceiling, a plane without perspective, two scenes of 160 random triangles) with and without strips, followed by a second pass without strips.

| State | Pixels whose Z differs from the reference | Holes under LEQUAL | EQUAL failures |
| --- | ---: | ---: | ---: |
| one texture, 64 and 32 px strips, all scenes | 0 | 0 | 0 |
| two textures, large surfaces, repeat without strips | 0–13 | 0–8 | 0–115 |
| two textures, large surfaces, 64 px strips | 0–157 | 0–79 | 0–254 |
| two textures, large surfaces, 32 px strips | 0–436 | 0–211 | 0–442 |
| two textures, random triangles, repeat without strips | 564–647 | 115–152 | 940–953 |
| two textures, random triangles, 64 px strips | 560–589 | 137–177 | 889–910 |

The chip defect with two textures:

- A pixel gets a Z value one horizontal step off, probably its neighbor's (the size is certain).
- It appears only with the Z test enabled and texturing on. Without textures, or with the “always” function, there are no errors (certain). It hits different pixels each time, so it is a race with texture fetching (probable).
- On a plane without strips: 0–2 pixels per screen; on a grid of 64 px quads 0–5; on a 32 px grid 15–31. With 64 px strips: 11–300 depending on angle and scale, up to 0.04% of the screen.
- How many such pixels Quake 3 frames have today was not measured.

**What follows.** Only one texture meets the plan's criterion (identical Z). The option therefore gets two levels: `texstrip=1` for one texture only, `texstrip=2` for two as well. The Quake 3 world uses two textures, so it needs level 2 and a separate image review. Color still differs by at most 2/31. These measurements used Z16. With Z24S8 the left and right scissor edges do not change Z either: 0 pixels on 800 random untextured triangles ([42](42-opengl-32bpp.md), section 5).

Gain with perspective and one texture, 64 px strips: wall 18.8 → 11.6 ms, ceiling 7.9 → 4.5 ms, tilted floor 6.7 → 4.1 ms, plain floor 5.4 → 5.0 ms, random triangles 39.8 → 35.0 and 33.2 → 31.3 ms.

`TEXCACHE` groups: `z` two textures, `u` one (24 s), `y` states, `x` angles and scales, `v` grids (11 s). Local results in `work/results/pipe/tex[zuyxv]1.txt`.

## Stage 1. Selection rule (done 22 Dec 2026)

`TEXCACHE` `g`, `h` and `i`: 310 cases (angles every 7.5° and 105–180°, scale 0.1–1.4 texels per pixel, 16–96 px strips, one and two textures, triangle width 96–1024 px, 64–256 textures, blending). Time in ns per pixel for two 256×256 textures, 1 texel per pixel, 1024 px wide:

| Angle | no strips | 32 px | 48 px | 64 px | 96 px |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0° | **13.7** | 17.9 | 16.3 | 15.1 | 14.6 |
| 15° | 27.9 | 20.3 | 18.4 | 16.9 | **16.4** |
| 30° | 38.2 | 20.7 | 18.9 | **18.7** | 28.4 |
| 45° | 46.6 | **20.1** | 21.1 | 25.5 | 32.5 |
| 60° | 53.8 | **19.2** | 23.4 | 27.0 | 44.6 |
| 75° | 57.8 | **18.3** | 21.2 | 27.1 | 53.2 |
| 90° | 55.7 | 17.4 | 15.7 | **14.4** | 52.0 |

The rule (`gl/texstrip.h`), certain within the measured range:

- **Controlling quantity:** the number of texture rows crossed by one screen row, that is width × |∂v/∂x| in texels of the mip level the chip samples. Losses start at about 50 rows with two textures and about 110 with one. From about 200 rows the chip refetches almost everything.
- **Strip width:** the largest of 64, 48, 32, 24 and 16 px at which a strip crosses at most 34 rows (36 with one texture), or 64 rows close to 90°.
- **Smallest triangle:** 96 px wide, with an area of 4096 px for two textures and 32,768 px for one (stage 4). The gain must cover 1.2 µs for each extra strip.
- **No strips:** textures that fit in the cache (up to 1024 texels with two, 2048 with one) and triangles close to 0°.

Average over all cases: 28.0 ns without strips, 14.3 with the rule, 14.1 with the best possible choice. The rule hurts in one case (45°, 64×64 texture, one unit: 16.3 → 18.5 ns). Blending gains just as much (45°: 48.8 → 21.1 ns).

Host test, no Tecra needed: `tools/tecra/tests/texstrip.c` (200,000 random triangles: strips are disjoint and leave no gaps; also compares the rule with the measurements).

## Stage 2. Counter in games (done 22 Dec 2026)

`coverage=4` in the ICD evaluates the stage 1 rule for each triangle and logs per frame, separately for one and two textures: triangles, strips, area and predicted gain. `tools/tecra/glcoverage.py` summarizes the log (up to 2048 frames). Area is counted before the Z test.

| Run | One texture | Two textures |
| --- | ---: | ---: |
| Quake 3 `demo001` 1024×768, `r_picmip 1` | 0.04% of the frame | 0.69 ms, 2.1% |
| Quake 3 `demo001` 1024×768, `r_picmip 0` | 0.39 ms, 1.1% | 1.75 ms, 4.9% |
| Serious Sam 640×480 (first 2048 frames) | 0.75 ms, 3.7% | 0.2% |
| Quake 2 1024×768 | 0.05 ms, 0.1% | 0 |
| Opposing Force 640×480 (first 2048 frames) | 0 | 0.08 ms, 0.2% |

Quake 3 and Serious Sam pass the 2% threshold, so stage 3 went ahead. Half-Life: Uplink was skipped because the Tecra has no recorded demo for it.

## Stage 3. `texstrip` option in the ICD (done 22 Dec 2026)

`TRIDGL.INI`: 0 off, 1 (default since 23 Dec 2026) only triangles with one texture, 2 also those with two. Code: `ts_emit` in `gl/hwtri.c`, rule in `gl/texstrip.h`.

- The same triangle is sent once per strip and only 0x2C84 changes. Strips lie on a common screen grid, are clipped to the program's scissor and do not overlap, so each pixel is drawn once, also with blending.
- Triangles below the area threshold are rejected by a single integer comparison. Textures that fit in the cache turn strips off at the state change.
- Never split: Z offset (`glPolygonOffset`), wireframe and points, and `frontsort` groups.
- Log at the end of the context: triangles, strips, area and predicted gain.

## Stage 4. Result (22–23 Dec 2026)

Full screen, `dither=0`, `flip=1`, `lazyfinish=1`, runs with and without the option alternated:

| Game | no strips | with strips | Gain |
| --- | ---: | ---: | ---: |
| Quake 3 1024×768, `r_picmip 1` | 33.66 ms, 29.7 fps | 33.37 ms, 30.0 fps (`2`) | 0.9% |
| Quake 3 1024×768, `r_picmip 0` | 35.95 ms, 27.8 fps | 34.74 ms, 28.8 fps (`2`) | 3.4% |
| Quake 3 1024×768, `texstrip=1` | as above | no difference | 0 |
| Quake 3 640×480, `r_picmip` 0 and 1 | 56.4 and 60.6 fps | 56.4 and 60.6 fps (`2`) | 0 |
| Serious Sam 640×480 | 19.87 ms, 50.3 fps | 19.41 ms, 51.5 fps (`1`); 19.56 ms (`2`) | 2.3%; 1.5% |
| GLExcess 1024×768, scene 11 | 12 fps (minimum 9) | 31 fps (minimum 24) (`1` and `2`) | 2.6× |
| GLExcess, scene 12 | 26 fps | 33 fps (`1` and `2`) | 27% |
| GLExcess, scene 1 | 28 fps | 33 fps (`1` and `2`) | 18% |
| GLExcess, all 12 scenes | 1161 XSMarks | 1221 XSMarks (`2`) | 5% |
| Quake 2 1024×768 | 29.3 fps | 29.3 fps (`1`) | 0 |
| Opposing Force 640×480 | 22.9 and 23.5 fps | 23.4 and 23.5 fps (`1`) | within run-to-run variation |

- **Conditions:** the Quake 3 640×480 rows, Quake 2, Opposing Force and the second run of each version in Serious Sam were measured while the AGP heap handed out no memory ([10](10-handover.md)), equally with and without strips.
- **Serious Sam:** the gain does not come from gameplay. It comes from one static intro screen (296 frames, two triangles covering 60% of the image, 5.2 ms each frame). In the rest of the 2048 counted frames the predicted gain is about 0.2 ms at most. Not measured at 1024×768, because the game starts at 640×480 despite the changed settings.
- **GLExcess:** scenes 1, 11 and 12 were measured twice (full run and repeat); the table shows the repeat. Levels 1 and 2 give the same result. Scene 7: 16 → 17 fps. The other eight scenes (one run) differ by at most 1 fps. Images: below.
- **Distribution in Quake 3 `r_picmip 0`:** the best 40-frame stretches gain 8–10% (33.7 → 37.3 fps), the worst lose about 1%.
- **Slowest frames:** Quake 3 `r_picmip 0` p95 55.9 → 54.0 ms; unchanged with `r_picmip 1` (52.1 and 52.4 ms).
- **CPU cost, level 2 at 1024×768:** about 0.2 ms per frame (`nokick=1`, `listkb=32`: 15.35 and 15.63 → 15.64 and 15.80 ms), above the planned 0.1 ms. A cheap pre-test (`ts_quick`) leaves 43 of the 124 large triangles per frame to the full rule. With the default `listkb` this mode overstates the cost, because almost every strip starts a new list with full state.
- **Quake 3 image:** 20 full 1024×768 frames, two runs each with and without strips. Noise between runs is 0–90 pixels per frame without strips and 0–66 with them. Consistent differences caused by strips: 5–5382 pixels (up to 0.7% of the frame), nearly all by one RGB565 level (up to 8/255), a few edge pixels by up to 90/255. No holes in lights and no seams between strips.
- **Image with rotated textures** (`GLBENCH t`, seven 640×480 screens: 45° and 90° rotation, four ONE/ONE layers, eight alpha layers, a tunnel with a second EQUAL pass, NEAREST filter, DST_COLOR): identical Z checksum, color different in 0–1.1% of pixels, nearly always by one RGB565 level (39 pixels by more, at most 25/255). Repeats are byte-identical. Screen time is 1.1–3.2× shorter.
- **GLExcess image:** 11–12 frames each from scenes 7, 11 and 12 with `texstrip=1` and without. The animation follows the clock, so only the scene starts can be compared pixel by pixel: three frames are identical. The rest show no seams, and column differences on the strip grid are the same as without strips.
- **Cost of level 1 in Quake 3 640×480** (four runs each): the first version added 0.18 ms per frame. After raising the one-texture threshold to 32,768 px and deferring the setup to the first large triangle it is 16.33 → 16.30 ms, so no cost. GLExcess kept its full gain; the `GLBENCH t` tunnel got 9% shorter instead of 25%.
- **Other `GLBENCH` images:** 36 images with `texstrip=0` and `2` compared with the driver from before the change: 32 identical. Four scenes with two textures and the Z test differ in 21–44 pixels with `0` and 22–48 with `2`, the same as two runs without strips (the Z defect from stage 0).
- **Final version in Quake 3 1024×768** (`texstrip` 0 / 1 / 2): `r_picmip 1` 33.66 / 33.67 / 33.38 ms (two runs each, 29.7 / 29.7 / 30.0 fps), `r_picmip 0` 35.93 / 35.93 / 34.77 ms (one run each, 27.9 / 27.8 / 28.8 fps). Level 1 changes nothing, level 2 gains 0.9% and 3.2%.
- **Installed driver (23 Dec 2026, `texstrip=1` by default, no `TRIDGL.INI` entry):** `GLBENCH t` images identical to the version checked earlier, Z checksum the same as with `texstrip=0`, time 1.1–3.2 times shorter; Quake 3 640×480 61.5 fps; GLExcess scene 11: 30 fps average (minimum 23).

**Assessment.** Strips pay off where a rotated texture at full resolution fills the screen: full-screen effects, rotated backgrounds and title screens (certain, GLExcess and the Serious Sam intro), and probably games where the camera rolls, such as flight simulators (not checked). In shooters, where walls have upright textures, the gain is 0–3.4%. Level 1, which leaves the Z buffer unchanged, is enough for the effects. Level 2 helps only in Quake 3, mainly with `r_picmip 0`. Level 1 is on by default (user's decision, 23 Dec 2026).

## Fallback

A transposed copy of the texture with u and v swapped. It only works near 90°, doubles the texture's card memory, and complicates texture replacement, but adds no edges or list words. Worth testing if the image with `texstrip=2` turns out to be unacceptable and stage 2 shows a lot of area near 90°.

Out of scope: Direct3D (the original HAL builds those lists).
