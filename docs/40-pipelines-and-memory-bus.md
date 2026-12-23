# Pixel pipelines, memory bus, and texture cache: what the chip can do and what we leave unused

22 Dec 2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL `new` · `PIPETEST`, `TEXCACHE` · [Polish version](../docs-pl/40-potoki-i-szyna.md)

**Conclusion.** Both pixel pipelines are running, and the driver has nothing left to switch on. The Tecra's memory bus is 64-bit: Toshiba's VBIOS configures it that way, and there is no second memory port. The headroom is elsewhere. The texture cache is small, and when a texture runs across the screen rows the chip slows down by up to 6.7×. Drawing such triangles in vertical 64 px strips cuts the time by up to 3.9×, with an identical image or rounding-level differences. Neither the original driver nor our ICD does this.

## 1. Pixel pipelines and texture units

Own command lists, off-screen 1024×768 target, two layers. Color writes disabled with mask 0x2C94 = 0 leave only the pipeline, with no memory traffic. Clock = 133.04 MHz (SR16/SR17 = D7/84). Two runs agree within 2%, usually 0.1%.

| Work | Mpix/s | Pixels per clock | Limit |
| --- | ---: | ---: | --- |
| rasterizer only (mask 0 or alpha “never”) | 264.7 | 1.99 | 2 pipelines |
| one bilinear texture from cache | 264.6 | 1.99 | 2 pipelines |
| two textures, nearest or bilinear | 132.4 | 1.00 | second texture takes a second clock |
| Z rejection | 430 | 3.2 | Z reads (860 MB/s) |
| 16 bpp color | 260 | 1.95 | 2 pipelines |
| 32 bpp color | 213–217 | 1.6 | memory (850–870 MB/s) |
| Z test and write, 16 bpp color | 123 | 0.92 | memory (738 MB/s) |
| one 256×256 texture, no writes | 162 | 1.2 | texture fetch |
| two 256×256 textures with writes | 64 | 0.5 | texture fetch |

- **Engine clock = memory clock = 133 MHz, 2 pipelines** (certain). This matches the brochure (332 Mpix/s = 2 × 166 MHz) scaled to the Tecra's clock.
- **One bilinear sample per pipeline per clock** (certain). The catalog figure of 1328 Mtex/s is 2 × 4 texels × 166 MHz, the same thing. Two textures always take two clocks, even without filtering, so no filter or format setting is missing.
- The Z test is wider than 2 pixels per clock (at least 3.2), which is why rejection is cheap.
- **No sign of a hidden switch** (probable). Every Trident driver we have for 9910, 8820, and 9960 (including the ones shared with the desktop Blade XP) writes the same constants to the protected registers 0x2F40–0x2F50 as ours. I did not poke unknown bits: with CR1B–CR1D that corrupted card memory ([33](33-d3d-plan.md)).

### Comparison with the catalog table

| Item | Table | Tecra | Match |
| --- | ---: | ---: | --- |
| vertex shaders | 0 | 0 in use; the 9910 HALs expose no hardware T&L ([17](17-tnl-driver-and-vbios.md)) | yes |
| pixel pipelines | 2 | 1.99 pixels per clock | yes |
| ROPs | 2 | 1.95 pixels per clock with 16 bpp writes | yes |
| texture units | 2 | 1.99 bilinear samples per clock | yes |
| pixel rate | 333 M/s | 264.7 M/s | 133 instead of 166 MHz clock |
| texel rate | 333 M/s | 264.6 M/s | 133 instead of 166 MHz clock |

The 333 figures are 2 × 166 MHz. At 133.04 MHz the limit is 266.1 M/s, and the chip reaches 99.5% of it (certain). The VBIOS sets the clock: the table at +6E6E has eight entries from 100 to 202 MHz, and POST always picks entry 3 (133.0 MHz, code at +268D). Entry 6 is 164.7 MHz, but with different SDRAM timings (85 A6 64 instead of 75 9D 63). The decompiled 6046 `.drv` contains no SR16/SR17 writes (probable), and `PowerSavingOn` (CR2A bit 0) is off on the Tecra, so nothing lowers the clock at run time. **The only thing separating the Tecra from the table is the clock, which this project does not change** (decision of 13 Dec 2026).

## 2. The 128-bit bus

| Evidence | What it shows | Certainty |
| --- | --- | --- |
| VBIOS +25BD | GRB8 is **not a strap read from the board**: POST writes byte 74h from the ROM (+7Bh) there and derives CR5D bit 0 from its bit 4. Toshiba therefore set 64 bits in the ROM for this board | certain (code), probable (meaning of the bit) |
| NT miniport 1047034 | names the chip from these bits: CR5D bit 0 = 0 or CR2A bit 7 = 1 is “Blade XP” (128-bit or dual port), CR5D bit 0 = 1 is “Blade T64” above 16 MB and “Blade T16” up to 16 MB. The T64 brochure says 64-bit. Tecra: CR5D = 03, CR2A = 50, 16 MB | certain |
| reading FB + 16 MB | where the `.drv` and HAL place the second port. All ones, writes do not stick | certain |
| bandwidth | at most 850–876 MB/s of the 1064 MB/s available at 64 bits (screen refresh alone takes about 94 MB/s). 32 bpp color stops at 213 Mpix/s; with 128 bits it would reach the pipeline limit of 265 | certain |

Bit 1 of 0x2126 (`InternalBusIs128`) was tested earlier: no gain ([33](33-d3d-plan.md)). What remains is CR5D bit 0, the memory controller configuration. **I did not try changing it.** If the upper 64 lines are not connected, half the data in card memory becomes random, and we do not know what Toshiba used those pins for. The markings on the memory chips would settle it for good.

With `EnableMemPatch` = 1 the `.drv` writes the same values to GR99–GR9C as the VBIOS does for 128 bits (00 00 BB 00), but it does so for every revision from 63h up, regardless of bus width. That is not evidence of 128 bits.

## 3. Texture cache

One 565 texture, 1 texel per pixel, no color writes:

| Angle of the u axis to the screen row | 256×256 [Mpix/s] | 128×128 | 64×64 |
| --- | ---: | ---: | ---: |
| 0° | 162 | 230 | 245 |
| 15° | 66 | | |
| 45° | 28 | | |
| 90° | **24** | 232 | 248 |

- At 90° with 256×256 a pixel costs about 41 ns, one line fetch per pixel (32 B line, probable). The cache holds 128 such lines but not 256 (about 4 KB, probable).
- **No effect** (certain): texture address, distance between the two units' textures (0 B–1 MB), pitch, pitch bits 13/29. Rearranging textures in card memory gains nothing.
- Format matters through its byte count: 256×256 at 0° gives 232 (L8), 162 (565 and 4444), 117 (8888) Mpix/s.

### Vertical strips

The same rectangle is drawn several times, each time with the scissor (0x2C84) set to the next 64 px strip. Lines fetched on one row of the strip are still cached on the next. The scene mimics the Quake 3 world: two textures (base 1:1, lightmap magnified 10×), Z test and write, color. Time in ms per 1024×768 screen:

| Angle | base 256×256 | with strips | base 128×128 | with strips |
| --- | ---: | ---: | ---: | ---: |
| 0° | 10.9 | 11.7 | 10.7 | 11.7 |
| 15° | 21.8 | 13.3 | 20.8 | 12.9 |
| 30° | 30.0 | 14.5 | 28.5 | 13.9 |
| 45° | 36.6 | 20.1 | 33.8 | 19.0 |
| 60° | 42.2 | 21.2 | 39.7 | 20.4 |
| 75° | 45.4 | 21.2 | 42.6 | 20.1 |
| 90° | 43.8 | 11.3 | 40.1 | 11.1 |

- **Image:** identical at 0° and 90°. At other angles up to 16% of pixels differ by at most 2/31 on a full-contrast noise texture (texture coordinates rounded from the new edge). A repeat without strips is bit-identical, so the difference comes from the strips.
- At 0° the 64 px strips cost 8%, so they should be used only for triangles with a large texture-row step per pixel that are wider than a strip. A 32 px strip is better at 45° (15.8 ms) and worse at 0° and 90°.
- Another route for angles near 90° is a transposed copy of the texture with u and v swapped. Not measured.

### How much of this a game will see

This is a synthetic worst case. In `demo001` (1024×768, `r_picmip 1`) dropping one mip level from the world base texture shortens the frame by only 1.44 ms of 39.6 ([35](35-multitexturing.md)), so the average gain from strips there will be 1–1.5 ms at most (estimate, about 3%). Expect more with `r_picmip 0`, in views with a large floor or ceiling, and in games with 256×256 textures. How much is unknown until measured in a game.

Perspective and the Z buffer have since been checked ([41](41-texture-strips-plan.md), stage 0). Not checked: strips with blending and in the original D3D path.

## 4. Next step

The `texstrip` ICD option is written and measured ([docs/41](41-texture-strips-plan.md)): Quake 3 1024×768 +0.9% with `r_picmip 1` and +3.4% with `r_picmip 0`, no gain in Quake 2 or in Quake 3 at 640×480, GLExcess scene 11 from 12 to 31 fps. Level 1 (one texture) is on by default.

## Reproducing

```sh
make -C tools/tecra/bench build/pipetest.exe build/texcache.exe
python3 -I tools/tecra/tecractl.py put tools/tecra/bench/build/texcache.exe 'C:\TRIDTEST\TEXCACHE.EXE'
python3 -I tools/tecra/tecractl.py run --timeout 40 --guard 'C:\TRIDTEST\TEXCACHE.EXE' 'C:\TRIDTEST\TEXC4.TXT' w
```

`TEXCACHE` without groups measures size, conflicts, pitch, format, direction, and the world scene (2 s); `a` angles and FB + 16 MB; `t` strip widths; `w` the strip table with image comparison (9 s). `PIPETEST` takes 2 s. The desktop freezes during a test. Local results in `work/results/pipe/`. Miniport: `work/tl/1047034/tridxpm.sys`, configuration from 1D3E0, names from 1CD09.
