# CyberBlade XP 3D engine registers (G1 stage)

Description of 3D engine state registers needed to draw in the OpenGL ICD (`docs/07`, G4 stage). Source: Direct3D 7 state sweep with `STATESWP.EXE` and capture of original HAL command lists (13 Dec 2026, 385 experiments, all without errors). Original code was used only to establish the multi-register packet format. Everything below describes hardware behavior in our own words.

**Confidence.** “Certain” means the original encodes that state this way, as directly visible in list captures. Images from our ICD in G4 will show whether the chip interprets a field as suggested by the D3D state name. Conclusions beyond the capture itself are marked likely or to be checked.

## Method

- `tools/tecra/bench/stateswp.c` creates a windowed D3D7 HAL device with a 256×256 (565) target, 16-bit Z buffer, and 256×256 565 texture with 9 mip levels. Each experiment has its own marker (1000 + number): set one state, draw a triangle, restore the original value, draw another triangle, Lock.
- List capture (`[hal] capture=4`, `CAPDUMP.EXE`) gives the words the original sent for each marker. `tools/tecra/g1map.py` tracks register values through the capture and shows, for each experiment, writes before the first triangle (value encoding) and before the second (restore).
- Groups: render states (Z, alpha, blending, culling, fog, stencil, Z bias), units 0 and 1 (combiner operations and arguments, addressing, filters, mipmaps), every texture format reported by HAL, sizes from 1×1 to 2048×2048.
- Run: `tecractl.py hal-new --capture 4`, reboot, `CAPDUMP - r`, `STATESWP`, `CAPDUMP C:\TRIDTEST\CAPG1.BIN`, then `g1map.py CAPG1.BIN STATESWP.TXT` (`--by-reg`, `--mark N`).

In a window, after each flush the original resends all state (about 50 registers), so every marker starts with a full set. Changed values appear as differences from the previous ones.

## Multi-register write packet (0x7F9x, 0x7FAx)

| Bits | Meaning |
| --- | --- |
| 31–22 | 0x1FE (`0x7F8…`), as in a single-register write |
| 21–20 | register count − 1 (1 or 2; 0 is regular `0x7F88`, 3 is `0x7FB0` series) |
| 19–10 | first register index: (register − 0x2000)/4 |
| 9–5 | with three registers: low 5 bits of middle index; with two, repeated high bits |
| 4–0 | low 5 bits of last index |

All registers in a packet lie in one 32-register block (shared index bits 9–5). Data words follow register order. Examples: `0x7F9C1305` = 0x2C10, 0x2C14; `0x7F9C270A` = 0x2C24, 0x2C28; `0x7FAC31AE` = 0x2C30, 0x2C34, 0x2C38; `0x7F9C8321` = 0x2C80, 0x2C84 (likely: matches shadow fields the original reads and captured values). Decoder: `capdec.py` (`multi_regs`, `writes`).

## Vertex and triangle command

**Vertex format (0x2818, word `0xFF80_0000 | v` where v is even), certain:**

| v bits | Meaning |
| --- | --- |
| 15 | z (float) |
| 14 | rhw (float) |
| 13 | diffuse color (ARGB 8888, one word) |
| 12 | specular color (ARGB 8888, alpha = fog factor); original enables it for specular and fog |
| 11–10 | u0, v0 (two floats) |
| 9–8 | u1, v1 (two floats, second unit) |
| 7–0 | primitive type: 0x20 triangles, 0x10 lines (mesh), 0x00 points |
| 22, 17–16 | constant 1, 1, 1 in every run (0x43 in bits 16–22) |

A vertex is x, y (floats in target pixels), then words in order z, rhw, color, specular, u0, v0, u1, v1, only for enabled bits. The original copies D3D values unchanged (same floats and ARGB). Example: triangle with color and one texture is 1 + 3 × 7 words.

**Triangle command (0x281C, word `0xFF80_0000 | v` where v is odd):**

| v bits | Meaning | Confidence |
| --- | --- | --- |
| 0 | draw command | certain |
| 4 | second texture unit enabled | certain |
| 7 / 5 | Gouraud (0x80) / flat (0x20) shading | certain (encoding); check which vertex supplies color |
| 15–9 | vertex slots (below): 0x8000 three new, 0x7000, 0x3800, and 0x4600 one new | certain (G5, images) |
| 16 | chip culling (with 0x2C04 bit 27) | certain (encoding) |
| 22, 21, 19 | constant 1 | certain |

**Vertex slots.** The chip remembers the last three vertices in slots S0, S1, S2 and draws triangle (S0, S1, S2). Command bits 9–15 specify how to change them before drawing; the command is followed by as many vertices as are new:

| Bits 9–15 | Slot update | Triangle | Typical use |
| --- | --- | --- | --- |
| 0x8000 | S0, S1, S2 = three new | (new, new, new) | first triangle |
| 0x7000 | S0 = S2, S2 = new | (S2, S1, new) | strip (every other triangle) |
| 0x3800 | S1 = S2, S2 = new | (S0, S2, new) | fan, strip, quad 0-1-2 / 0-2-3 |
| 0x4600 | S0 = S1, S1 = new | (S1, new, S2) | second triangle of quad 0-1-3 / 1-2-3 |

Established from original path B code (compare indices with previous triangle) and checked in ICD: `GLBENCH` images using this encoding are pixel-identical; Quake 3 differs from sending full triangles by the same amount as two unchanged runs (random game effects). [KS](30-tnl-command-retention-and-rejection.md) confirmed command and S2 slot behavior across lists after F5 synchronization and target-state writes. Not all state changes or engine takeover by another context were tested.

**2D operations before a triangle (certain, 23 Dec 2026).** The chip holds the first triangle after a copy or a fill until the 2D engine is done, but it carries out the register writes behind that triangle at once. The triangle then gets the wrong state, and switching bit 7 of 0x2D00 on (the second texture unit) stops the chip, because the vertices carry no coordinates for it. Switching it off, or a change that keeps the number of textures, only spoils the image ([07](07-opengl.md)). The second triangle does wait for the first one, so after 2D operations it is enough to send a triangle outside the clip window first, with the same state ([43](43-glide-plan.md)). A 2D operation itself waits for earlier triangles in the same list, but right behind a triangle the chip can stop on it when the CPU writes to the card's memory at the same time. Only the same kind of triangle outside the window before the operation, or the end of the list, prevents that; empty words do not.

**Texture cache (certain, 24 Dec 2026).** A 2D copy into a texture does not clear it: a triangle drawn afterwards without writing the texture registers reads the old contents (`GLTEXCP same`: 6304 such triangles, all wrong). Writing the block of texture registers clears it, even with unchanged values and even while the copy still waits for the 2D engine (0 wrong in 28,800). Which register of the block is enough was not checked. A new list with the full state clears it too.

**Culling.** For D3D CULL_CCW (default), original uses the chip: sets 0x2C04 bit 27 and command bit 16. CULL_CW is done on CPU (triangle omitted from list). The chip likely rejects only one orientation; the other can be obtained by swapping vertex order (to be checked).

**Points and mesh.** Original sends a command without bit 15 and different words (12 per triangle, `docs/03`); not decoded, Quake 3 does not use this.

## Render target, Z buffer, stencil

| Register | Contents | Confidence |
| --- | --- | --- |
| 0x2C50 | render target address in card memory (bytes) | certain |
| 0x2C54 | target pitch in bytes; on pitch change both drivers clear bits 0–12. For COPY, bits 16–31 are 0x0C11 for 565, 0x0C32 for XRGB8888, 0x0C33 for ARGB8888 | certain (32 bpp: `GLBENCH B`, 23 Dec 2026, [42](42-opengl-32bpp.md)) |
| 0x2C80 | vertical clip rectangle: bits 0–10 = bottom (row after rectangle), 16–26 = top, bit 15 = 1; original writes bottom = target height, top = 0. A different top also changes the Z of the triangles drawn (up to 3 steps of 2⁻²⁴ and a fraction of the slope), because the chip starts from a different row; bottom, left and right do not ([42](42-opengl-32bpp.md), section 5) | certain (G1; top from Trident 6077 ICD, scissor in `GLBENCH x`, effect on Z in `GLBENCH G`) |
| 0x2C84 | horizontal clip rectangle: bits 0–10 = right (column after rectangle), 16–26 = left, bit 29 = 1 for a 565 target, 0 for a 32 bpp target (as HAL 6046 writes it) | certain (same) |
| 0x2C94 | color write mask in ARGB 8888 bit layout even for 565 target (0x00FF0000 = R, 0x0000FF00 = G, 0x000000FF = B; 0 = no color write). On an ARGB8888 target two values do not act as a mask: 0x00FFFFFF writes alpha 0 and 0xFF000000 writes nothing. RGB only and alpha only are done by blending (below) | certain (`GLBENCH x`, 13 Dec 2026: mask 0xF800 wrote G; `GLBENCH B`, 23 Dec 2026) |
| 0x2C24 | Z buffer address (bytes) | certain |
| 0x2C28 | bits 0–12 = Z pitch in bytes; bit 13 = always 1; bits 16–17 = format (0 = 16-bit, 3 = 24-bit Z + 8-bit stencil); bit 28 = W buffer; bits 29–31 = Z function | certain |
| 0x2C2C | constant 0x70000000 sent before Z buffer | certain |
| 0x2C60 | stencil write mask (bits 0–7) | certain |
| 0x2C64 | stencil compare mask (bits 0–7) | certain |
| 0x2C68 | stencil reference value (bits 0–7) | certain |
| 0x2C6C | stencil buffer address (same as Z for 24+8 format) | certain |
| 0x2C70 | bits 25–27 = stencil function, 22–24 = fail operation, 19–21 = Z-fail operation, 16–18 = pass operation; bits 0–15 = stencil pitch in bytes (0x400 for a 256 × 4 B buffer) | certain (fields and pitch: stencil in `GLBENCH x` matches swrast) |

**Compare function** (Z, alpha, stencil): code = D3DCMP − 1, i.e. 0 never, 1 less, 2 equal, 3 less or equal, 4 greater, 5 not equal, 6 greater or equal, 7 always (certain).

**Stencil operation:** code = D3DSTENCILOP − 1: 0 keep, 1 zero, 2 replace, 3 increment with saturation, 4 decrement with saturation, 5 invert, 6 increment with wrap, 7 decrement with wrap (certain).

**W buffer** (`ZENABLE` = USEW): original sets bit 28 and reverses the function (less or equal becomes greater or equal), because the chip then stores 1/w and nearer means larger (certain, `GLDPROBE w`, 2026-12-23). Vertex z has no effect in this mode. In a 16-bit buffer the value is a 4.12 number: four exponent bits and twelve mantissa bits.

| 1/w | Stored value |
| --- | --- |
| 2.0 | 0xFFFF (saturated) |
| 1.0 | 0xF000 |
| 0.5 | 0xE000 |
| 0.3 | 0xD333 |
| 2⁻¹⁵ and below | 0x0000 |

1/w is interpolated linearly between vertices. Function codes are the same as for Z. With the 24 + 8 format the number has five exponent bits and nineteen mantissa bits: 0x780000 for 1/w = 1, 0x880000 for 4, so it does not saturate at 2.

**Z formats reported by HAL:** 16-bit, 32-bit (24 Z + 8 stencil), 32-bit without stencil. Encoding of 32-bit no-stencil format in 0x2C28 was not measured.

## Enable bits 0x2C00 and 0x2C04

| Bit | 0x2C00 | Confidence |
| --- | --- | --- |
| 4 | always 1 | certain |
| 8 | stencil test | certain |
| 9 | compressed texture (DXT) on unit 0 | certain (encoding) |
| 12 | Z bias | certain |

| Bit | 0x2C04 | Confidence |
| --- | --- | --- |
| 0 | dithering | certain |
| 1 | alpha blending | certain |
| 2 | fog | certain |
| 3 | specular color | certain |
| 8 | perspective (always 1; original ignores `TEXTUREPERSPECTIVE`) | certain |
| 9 | texturing on unit 1 | certain |
| 10 | texturing on unit 0 | certain |
| 15 | alpha test | certain |
| 19 | Z write | certain |
| 20 | Z test | certain |
| 22 | card-memory write queue (`docs/03`, `docs/06`) | certain |
| 27 | chip culling | certain (encoding) |
| 6, 7, 18, 23, 25 | always 1 in D3D state, meaning unknown | — |

**Z writes do not depend on the Z test** (certain, `ALPHA0.EXE`, 26 Dec 2026): with bit 20 = 0 and bit 19 = 1 the chip writes Z. The original sets bit 19 from `ZWRITEENABLE` alone, so with `ZENABLE=0` its Direct3D writes Z, although by the DirectX documentation it should not.

Bit 5 enables the texture color key (certain, `GLDPROBE k`, 2026-12-23): a texel whose every component lies between 0x2D1C (lower bound) and 0x2D18 (upper bound), both ARGB 8888 and inclusive, is not drawn. Its Z write is skipped too (certain, test `t33` in `glide/tests`). The depth buffer itself can also be bound as a 565 texture. The chip expands 565 texels by bit replication, with alpha 0xFF. With linear filtering, dropped texels leave no halo. For palettes the comparison follows the palette lookup; an exact color did not match (low bits differ), but alpha 0 in the palette entry with the range 0x00000000–0x00FFFFFF works.

## Alpha test and blending

**Small overlapping triangles right after each other (probable, 23 Dec 2026).** The same list of random triangles, replayed on a clean image, gives 1 to 14 different pixels in about half of the runs (`rchk` in `glide/replay.c`). The colour differences lie where the first rows of a blended triangle meet the last rows of the previous one: the chip then sometimes reads the colour from before it. Z behaves the same way. It does not show in games or in the test images.

**0x2C34:** bits 29–31 = alpha-test function, bits 16–23 = reference value (certain). A pixel rejected by the alpha test saves the chip about 2.5 ns when blending would not have changed it anyway (16 bpp, certain, `ALPHA0 t`). **0x2C30, 0x2C38:** zero in all runs.

**The bilinear filter lowers alpha** (certain, 2026-12-23, test `t36` in `glide/tests`). The chip truncates fractions in both filter steps, so a constant alpha of 255 reaches the test as 253 (76% of pixels), 254 (24%) or 255 (0.4%). Only values whose low nibble is zero, such as 128, pass without loss, and so does point sampling. An "equal to 255" test therefore rejects almost all of an opaque texture. `glide2x.dll` shifts the threshold by this loss (`alpha_test` in `glide/cb.c`).

**0x2C3C, blend factors** (certain for 565, XRGB8888 and ARGB8888): bits 16–31 = source factor, bits 0–15 = destination factor, same code in both halves.

| Factor | Code |
| --- | --- |
| zero | 0x0000 |
| one | 0x4100 |
| source color | 0x0420 |
| 1 − source color | 0x4520 |
| source alpha | 0x0820 |
| 1 − source alpha | 0x4920 |
| destination color | 0x1040 |
| 1 − destination color | 0x5140 |
| destination alpha | 0x0C40 |
| 1 − destination alpha | 0x4D40 |
| saturated source alpha (as source) | 0x1500, without destination alpha 0x0100 |

**"1 − source color" as the destination factor never reaches 1** (certain, `BLENDTST`, 2026-12-27). With a black source the chip multiplies the destination by 255/256 and truncates, so the darkest levels (1–3 in R and B, 1–15 in G) lose one step. "1 − destination color" with "one" is the same formula without this loss ([47](47-unreal-tournament.md), section 1).

**The x and y coordinates are not rounded to fractions of a pixel** (certain, `EDGETST`, 2026-12-27). Pixel n belongs to a triangle when the left or top edge is at n or before it; at n + 0.000001 it no longer does ([47](47-unreal-tournament.md), section 2).

Code layout (certain, `GLBENCH B`, all 72 pairs on three target formats): bits 10–14 (mask 0x7C00) are the color factor, bits 5–8 (0x01E0) a separate alpha factor.

| Field | 0 | 1 | 2 | 3 | 4 | 5 | “1 −” |
| --- | --- | --- | --- | --- | --- | --- | --- |
| color, bits 10–12 | zero | source color | source alpha | destination alpha | destination color | min(As, 1 − Ad) | bit 14 |
| alpha, bits 5–6 | zero | source alpha | destination alpha | | | | bit 8 |

“1 − zero” is one (0x4100). The two fields can hold different codes, so the chip does `glBlendFuncSeparate` by itself. Destination color or alpha is preserved the same way: a zero, one pair in its field. For a target without alpha, the original maps destination alpha to one (0x4100) and 1 − destination alpha to zero. D3D BOTH SRC ALPHA and BOTH INVSRCALPHA combine two codes.

## Fog

| Register | Contents | Confidence |
| --- | --- | --- |
| 0x2C08 | mode: 0x10 = vertex fog (specular-color alpha), 0x1A = linear table, 0x1B = exponential table (EXP and EXP2) | certain |
| 0x2C0C | fog color (RGB 888) | certain |
| 0x2C10 | fog start (float) | certain |
| 0x2C14 | 1 / (end − start) (float) | certain |
| 0x2CBC | 0x00020000 before loading table | certain |
| 0x2CC0 | table data port: 64 words × 4 bytes = 256 entries, entry 0 in least-significant byte of first word | certain |

Vertex fog works in ICD (`GLBENCH x`, image 224 matches swrast): specular-color word alpha = GL fog factor (255 = no fog), RGB 888 color in 0x2C0C as 0x00RRGGBB, 0x2C04 bit 2. The same format bit (12) carries specular color (0x2C04 bit 3), added after texturing as GL `SEPARATE_SPECULAR_COLOR` (certain).

With exponential mode the table rises from 1 to 255, so it stores fog amount (0 = none, 255 = full). Quake 3 makes fog in its own textured passes, so G4 needs only vertex and linear fog.

In mode 0x1B the table index (certain, `GLDPROBE m`, 2026-12-23) depends only on the vertex 1/w, not on z, also with a W buffer. The scale is logarithmic, 8 entries per doubling of w. Entry i applies up to and including w = 2^(⌊i/8⌋ − 7) · 8 / (15 − i mod 8): 0x3F for w = 1, 0x47 for w = 2, and the whole table reaches w = 2²⁴. The formula matches 64 measured points from w = 1 to about 55,000. The chip does not interpolate between entries, so large triangles show steps. The specular word in the vertex is not required.

## Z bias

0x2C00 bit 12 enables offset; 0x2C1C = −bias as float (−1.0, −8.0, −16.0 for `ZBIAS` 1, 8, 16); 0x2C20 = −(bias · 1024) − 1 as integer (0xFFFFFBFF for 1). Encoding certain; check which register works with 16-bit buffer. `glPolygonOffset` (Quake 3 decals) will map to these two fields in G4.

## Textures

**Mip-level slots.** Chip has a shared pool of at least 10 slots (0–9) for mip levels of both units. The original driver uses 12 (0–11: addresses up to 0x2D7C, pitch 0x2D94, widths up to 0x2DAC, heights up to 0x2DC4; on overflow it splits them 6 + 6); the ICD uses 10 for now (12 to be checked on hardware, [38](38-second-texture-unit.md)). Each slot has an address, pitch, width, and height:

| Registers | Slot contents | Confidence |
| --- | --- | --- |
| 0x2D50 + 4·n | level address in slot n (bytes) | certain |
| 0x2D80–0x2D94 | pitch: two slots per register, bits 16–28 even slot, 0–12 odd slot; bits 29 and 13: the original sets them in every slot of both units except the register shared by unit 0's final slot and unit 1's first slot (when unit 1's first slot is odd, both halves go without the bit). They do not affect level selection ([38](38-second-texture-unit.md)); meaning unknown | certain (pitch) |
| 0x2D98–0x2DA8 | width: two slots per register, in each half bits 12–15 = log2, bits 0–11 = width in texels | certain |
| 0x2DB0–0x2DC0 | height, same encoding as width | certain |

Pitch is width times bytes per texel, minimum 16 bytes. For DXT1 pitch = width/2; for DXT2–5 = width (4 or 8 bits per texel).

Unit 0 uses slots starting at 0 (256×256 with mipmaps: 0–8). Unit 1 starts at slot 9 in these runs. When unit 1 is disabled, original writes further unit 0 values to slot 9.

| Register | Contents | Confidence |
| --- | --- | --- |
| 0x2D38 | bits 28–31 = first slot of unit 0, bits 24–27 = first slot of unit 1; bits 15/14 = U/V border for unit 1 | certain |
| 0x2D30 | unit 0: bits 28–31 = last slot (8 with 9 levels, 0 without mipmaps), 24–25 = mip filter (0 none, 1 nearest, 2 linear), bit 27 = anisotropic filter, bits 16 and 19 = linear minification filter, bits 10 and 13 = linear magnification filter, bits 0–9 = LOD bias (fixed point with 5 fractional bits: +1.0 = 0x020, −1.0 = 0x3E0) | certain (encoding), likely (meaning of bits 28–31 and 0–9) |
| 0x2D34 | unit 1, same layout as 0x2D30 (0x90092520 for one 128×128 texture in slot 9); bits 0–9 depend on the unit-1 mipmap filter: without mipmaps bits 5–9 = unit-1 slot (zero selects slot 0); with mipmaps a unit-1 LOD bias as in 0x2D30, and the first slot comes from bits 24–27 of 0x2D38 ([38](38-second-texture-unit.md); `first1 << 5` with mipmaps shifted the level by first1). In perspective unit 1 picks more detailed levels than unit 0 (derivative without the 1/w gradient term, probable, 38) | certain (bits 0–9), probable (perspective) |
| 0x2DC8 | log2: bits 28–31 unit 0 width, 24–27 unit 1 width, 20–23 unit 0 height, 16–19 unit 1 height; low byte 0xFF | certain |
| 0x2DD4, 0x2DD8 | coordinate scale for units 0 and 1: bits 16–31 = 4096/width, bits 0–15 = 4096/height (exception: size 1 gives 0x400 and 0x4) | certain (2–2048), check size 1 |
| 0x2D28 | border color (ARGB) | certain |
| 0x2D08 | TEXTUREFACTOR (ARGB) | certain |

With `MAXMIPLEVEL` = 2, original shifts first slot (0x2D38) to 2. If texture has one level, original does not send LOD bias or mip filter.

**0x2D00, unit 0 (certain):**

| Bits | Contents |
| --- | --- |
| 1–0 | U addressing: 1 wrap, 2 mirror, 3 clamp |
| 4–3 | V addressing, same codes as U |
| 2 | set for DOTPRODUCT3 on alpha; original does not clear it afterward |
| 7 | 0 = write applies to unit 0, 1 = unit 1 (likely, see below) |
| 15–10 | texture format (table below) |
| 29–18 | unit 0 alpha operation (12-bit code, table below) |

Border mode is clamp plus a bit in 0x2D10 (unit 0: bit 15 for U, bit 14 for V) or 0x2D38 (unit 1); checked by image (`GLBENCH c`, GLB231); color 0x2D28 is shared by both units. With unit 1 enabled, original writes 0x2D00 twice: first with bit 7 clear and unit 0 settings, then with bit 7 set and unit 1 addressing. Register likely has two banks selected by bit 7 (to be checked by image).

**Texture formats** (bits 10–15 of 0x2D00 for unit 0; same code in bits 2–7 of 0x2D0C for unit 1), certain:

| Code | Format |
| --- | --- |
| 0x02 | 4-bit palette |
| 0x03 | 8-bit palette |
| 0x08 | L8 |
| 0x0A | A8L8 |
| 0x18 | DXT1 (with 0x2C00 bit 9) |
| 0x19 | DXT2, DXT3 |
| 0x1A | DXT4, DXT5 |
| 0x20 | X1R5G5B5 |
| 0x21 | R5G6B5 |
| 0x22 | A1R5G5B5 |
| 0x23 | A4R4G4B4 |
| 0x24 | X8R8G8B8 |
| 0x25 | A8R8G8B8 |

**Palette** (certain, `GLDPROBE pfo`, 2026-12-23). Port 0x2CC0 takes it in groups of 16 words, each preceded by 0x2CBC = bank · 0x10000 + first entry number. A word is ABGR (R in the lowest byte, like `PALETTEENTRY`), unlike the other registers. Linear filtering works on colors after palette lookup, and palette alpha is filtered and works in the alpha test.

- Bank 0 belongs to unit 0, bank 1 to unit 1. If 0x2C04 bit 9 is clear (one texture) while loading, the write reaches both banks; if set, only the selected one.
- With one texture, the two pixel pipes use the palettes of both units alternately. After drawing with two different palettes the palette must be reloaded, or every other pixel has the wrong color (likely: inferred from four load orders).
- Changing the palette between triangles within one list works without waiting and costs about 6.8 µs.

**Address and pitch** (certain, `GLDPROBE a`, 2026-12-23). Texture addresses have 4-byte granularity; the chip ignores the two low bits. Pitches of 4 and 8 bytes work, also 24 and 40; 2 bytes does not. The original uses at least 16.

HAL reports bump (DuDv) formats, but original sends regular 16- and 32-bit format codes for them. Sizes from 1×1 to 2048×2048, including rectangular (e.g. 256×8, 2048×1), work.

## Combiners

Two units. Color: 0x2D04 (unit 0) and 0x2D14 (unit 1), bits 16–31 = operation, bits 0–15 = color and alpha arguments. Alpha: unit 0 operation in 0x2D00 bits 18–29, unit 1 in 0x2D10 bits 16–27. All certain (encoding).

**Color arguments.** Unit 0 has 2-bit fields; unit 1 has 3-bit fields:

| Field | Unit 0 (0x2D04) | Unit 1 (0x2D14) |
| --- | --- | --- |
| argument 1: source | bits 12–13 | bits 13–15 |
| argument 1: complement / alpha in color | bit 10 / bit 11 | bit 11 / bit 12 |
| argument 2: source | bits 8–9 | bits 8–10 |
| argument 2: complement / alpha in color | bit 6 / bit 7 | bit 6 / bit 7 |

Color source codes: 0 specular, 1 diffuse, 2 this unit's texture, 3 TEXTUREFACTOR, 4 previous unit result (unit 1 only). For unit 0, “previous result” is diffuse (code 1). Original encodes specular with “alpha in color” the same as plain specular.

**Alpha arguments** (same fields for both units): argument 1 bits 4–5, complement bit 3; argument 2 bits 1–2, complement bit 0. Codes: 0 diffuse, 1 previous unit result, 2 texture, 3 TEXTUREFACTOR. Original encodes specular as 1.

**Color operations** (16 bits, same on both units) and **alpha operations** (12 bits):

| D3D operation | Color | Alpha |
| --- | --- | --- |
| DISABLE | 0x2C04 bit 10/9 = 0 | 0xC00 |
| SELECTARG1 | 0x0400 | 0x400 |
| SELECTARG2 | 0x0C00 | 0x800 |
| MODULATE | 0x0010 | 0x008 |
| MODULATE2X | 0x0011 | 0x009 |
| MODULATE4X | 0x0012 | 0x00A |
| ADD | 0x0504 | 0x804 |
| ADDSIGNED | 0x0544 | 0x844 |
| ADDSIGNED2X | 0x0545 | 0x845 |
| SUBTRACT | 0x0084 | 0x084 |
| ADDSMOOTH | 0x0C14 | 0x80C |
| BLENDDIFFUSEALPHA | 0x0CA0 | 0x8A0 |
| BLENDTEXTUREALPHA | 0x0CA8 | 0x890 |
| BLENDFACTORALPHA | 0x0CA4 | 0x898 |
| BLENDTEXTUREALPHAPM | 0x052C | 0x514 |
| BLENDCURRENTALPHA | 0x0CB0 | 0x89C |
| PREMODULATE | 0x001C | same as SELECTARG1 |
| MODULATEALPHA_ADDCOLOR | 0x0508 | 0x000 |
| MODULATECOLOR_ADDALPHA | 0x0810 | 0x000 |
| MODULATEINVALPHA_ADDCOLOR | 0x050C | 0x000 |
| MODULATEINVCOLOR_ADDALPHA | 0x0B10 | 0x000 |
| BUMPENVMAP, BUMPENVMAPLUMINANCE | 0x0000 | 0x000 |
| DOTPRODUCT3 | 0xC05A | 0x000 and bit 2 of register 0x2D00 (unit 0) or bit 0 of 0x2D10 (unit 1) |

In both fields, the low two bits are result scale (1×, 2×, 4×), and adding −0.5 (ADDSIGNED) is bit 6 (likely). Full field layout is not derived because ICD only needs this table.

**`glTexEnv` equivalents** (for G4): GL_REPLACE = SELECTARG1(texture) for color and alpha; GL_MODULATE = MODULATE(texture, previous); GL_DECAL = BLENDTEXTUREALPHA for color and SELECTARG2 for alpha; GL_ADD = ADD for color and MODULATE for alpha. GL_BLEND has no single-unit equivalent. `GL_ARB_texture_env_combine` maps to the same table (image-checked for REPLACE, MODULATE 1×/2×, ADD, ADDSIGNED 1×/2×, SUBTRACT, BLENDDIFFUSE/TEXTURE/FACTOR/CURRENTALPHA with complement and alpha-in-color arguments, `GLBENCH c`, GLB230), except INTERPOLATE with arbitrary argument.

## Unit 1 and other registers

| Register | Contents | Confidence |
| --- | --- | --- |
| 0x2D0C | bits 2–7 = unit 1 texture format; 0x30000000 in bits 28–31 | certain |
| 0x2D10 | bits 16–27 = unit 1 alpha operation; bits 14/15 = unit 0 V/U border; bits 30–31 = 1; 0x400 in bits 0–15 | certain |
| 0x2D74 | level address in slot 9 (here: unit 1 texture) | certain |
| 0x2D94 | slots 10 and 11 (pitch 0, bits 29 and 13 set) | likely |

## What the sweep did not resolve

- Which vertex supplies color for flat shading (command bit 5).
- Point and line words.
- 32-bit Z format without stencil.
- Whether 0x2D00 has two banks selected by bit 7.
- `TEXCOORDINDEX`: headers did not change, so original rearranges vertex words.
- Number of mip slots in pool and whether there is a third unit (2048×2048 texture with mipmaps has 12 levels).

G4 will check these with images from our ICD, and some with a second sweep (32-bit desktop).

## Full MMIO read and T&L search (13 Dec 2026, `MMIOSCAN.EXE`, `work/results/tl/`)

`MMIOSCAN` reads BAR1 0x0000–0xFFFF twice (50 ms apart), under Win16Mutex, with chip idle, avoiding ports with side effects (VGA mirror 0x300–0x3FF, 2D data port 0x2160–0x217F, vertex port 0x2820–0x286F). Read only.

- Chip decodes only 0x2100–0x2FFF. Everything else in 0x0000–0xFFFF reads as 0xFFFFFFFF, including 0x2380–0x27FF (certain).
- Readable blocks: 2D registers 0x2100–0x21FF (mirrored every 0x40/0x80), 0x2280–0x2284, list unit 0x2300–0x236C, status 0x2800, format and command 0x2818–0x281C, 0x2A00–0x2AAC, 0x2C00–0x2C04, 0x2F04–0x2F08, and 0x2F40–0x2F50.
- Other 3D registers (0x2C08–0x2DFF, including 0x2D94 just written by ICD) read as 0: state registers are write-only (certain). Reads therefore cannot find hidden registers in gaps in this area.
- **0x2A00–0x2AAC (new, no driver writes there):** floats and colors for one vertex. In this capture, 0x2A00 = 319.5, 0x2A04 = 31.5, then 0.3125, 0.4375, 0.447, 0.385, 1.0, color 0xFF7F7F7F. 0x2A40–0x2A78 has the same data; 0x2A80–0x2AAC has a different field layout. [KY and KM controls](26-tnl-vertex-selection.md) indicate that both copies of XYZ hold the top vertex of the last triangle, and the left one on a tie. Selection remains the same after permuting input order. We do not assign copies to particular slots. [KS–KN controls](30-tnl-command-retention-and-rejection.md) show that after a discard 2A1Ch may contain previous RHW. Check bit 0 in 2A28h and 2A68h. For tested triangles, 2A90h and 2A98h show RHW increments along an edge, and 2A94h shows the corresponding Z increment scaled by 2³⁰.

T&L conclusion: no readable block for matrices, lights, or untransformed vertices; the only unknown block holds a vertex already in screen pixels. This does not rule out write-only hidden registers in 0x2C00–0x2FFF; checking would require test writes to unknown registers (risk of chip hang). Together with driver analysis (`docs/03`): no evidence of hardware T&L.
