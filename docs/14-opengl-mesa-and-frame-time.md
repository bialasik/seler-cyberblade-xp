# OpenGL on CyberBlade XP. Reducing slow frame times and choosing what to optimize in Mesa

16.12.2026 · Tecra 8200, 9910 rev. 63h, Windows 98 SE. Static analysis of source code,
listings and previously captured data. No new driver runs, simulations or measurements.
This supplements the [driver architecture](13-architecture-and-performance.md) and
[G5 results](09-opengl-performance-16bpp.md).

**I would keep Mesa 7.8.2 and change two parts of the ICD.** Before TNL, reuse vertex
positions. After TNL, identify large screen areas that demonstrably need no work. The
first change helps with many models, small batches and repeated material passes.
The second is more likely to reduce spikes to 80–96 ms. Both can work without knowing
the game, texture names or frame numbers.

| Goal | First investment | Evidence needed before enabling it |
|---|---|---|
| Slowest frames at 1024×768 | Keep original vertices for large blended layers and restrict rasterization to rectangles | Cost of extra packets, sample agreement at edges and actual filter footprint |
| Average at 1024×768 | Background at the Clear value, work between EQUAL passes, locality of world reads | Area after current sorting and clipping, cost of Z reads in the specific state |
| Heavy geometry at low resolutions | Cache positions within a CVA lock and validate materials less often | Hits before TNL, active CPU time and clipping agreement |
| 2D games and windowed applications | Version resources, reduce VRAM → CPU transfers and issue short batches without waiting | Breakdown of swrast fallback, Lock and synchronization causes |

## 1. How much time do we need to save?

Quake III Arena Demo 1.11, `demo001`, 1024×768, RGB565/Z16, full screen,
`dither=0`, `r_picmip 1`, lightmaps, lights and particles. I distinguish two baselines
because [glFinish](https://learn.microsoft.com/en-us/windows/win32/opengl/glfinish)
requires previous operations to have completed. With `lazyfinish=1`, `hwtri_finish`
does not guarantee this.

| Earlier run | ms per frame or interval | Gap to 35 fps (28.57 ms) |
|---|---:|---:|
| Standard Finish, no Flip, 23.4 fps | approx. 42.74 | 14.17 |
| Standard Finish, Flip, 23.8 fps | approx. 42.02 | 13.45 |
| `goal35-exit`, Flip and lazyfinish | 36.70 | 8.13 |
| `q35-front`, adding frontsort | 35.86 | 7.29 |
| `q35-aclip`, adding alphaclip | 35.48 | 6.91 |

The first two rows convert rounded FPS from an earlier series. The rest use exact
totals for 1345 intervals. These runs used different ICD versions. Both `frontsort`
and `alphaclip` are experimental. Comparing game samples with alpha clipping on and
off revealed 147 differences, 82 outside the upper left area. The GLBENCH z image
test did not trigger alpha clipping. **Full rendering accuracy at 28.2 fps remains unverified.**

The final run needs to drop from 47.725 s to 38.429 s. Even cutting each of the
68 longest intervals to 28.57 ms would recover only 2.76 s of the required 9.30 s.
The six longest account for just 0.41 s of possible savings under that assumption.
This is why the worst scenes and total demo time deserve separate evaluation.

### A new breakdown of existing data

Group triangles by blended area with a destination factor other than ONE.
Repeated coverage counts each time. Areas precede Z and alpha testing and
the `sq_tri` optimization. The world column covers two-texture draws without
blending. Times are averages in ms.

| Blended area [Mpix] | Intervals | World [Mpix] | goal35-exit | q35-front | q35-aclip | ≥50 ms in aclip |
|---|---:|---:|---:|---:|---:|---:|
| Below 0.5 | 737 | 1.387 | 30.40 | 29.40 | 29.35 | 1 |
| 0.5 to <1 | 220 | 1.358 | 34.96 | 34.24 | 33.96 | 3 |
| 1 to <2 | 235 | 1.374 | 43.99 | 43.40 | 42.56 | 40 |
| 2 to <4 | 120 | 1.466 | 53.44 | 52.73 | 51.40 | 72 |
| At least 4 | 31 | 1.432 | 79.89 | 79.28 | 77.87 | 31 |

In **all 151 intervals at or above 2 Mpix**, the two largest layers include object
1229 or 1233 with SRC_ALPHA / ONE_MINUS_SRC_ALPHA. Counting just these two objects'
entries in the top two yields **at least 82.45%** of this category's area in those
intervals, 86.69% in the group at or above 4 Mpix and 51.76% overall. These are
lower bounds on area share. Time share is unknown. The log stores only the two
largest blended layers and does not identify the effect. The high values fit nearby
overlapping sprites.

In the six frames described in [09](09-opengl-performance-16bpp.md), disabling dynamic
lighting changed 96.11 to 95.88 ms. In the broader set of 68 slow intervals the change
was 70.94 → 64.38 ms. Lighting explains some slowdowns. The largest spike persists
without it.

**Reading the numbers.** In `work/results/q3/` I used the last 1345 `cover` records in
`q35-persp.tridgl` and the last 1345 `times` values from each timing file. For
i = 0…1342 I pair area with interval i+2 as in [09](09-opengl-performance-16bpp.md).
The raw `cover` number is i+33 and the `frame` number in the separate geometry trace
is i+34. Group area is column 8 with the `cover` number at 0. Texture entries start
at 9 and 17, area is 6 columns further on, and the blend pair is `03020303`. Total
`dropped` is 0. With offsets 0, 1, 2 the mean for the 151 heavy scenes in aclip is
55.50 / 56.24 / 56.84 ms. The relationship is clear despite uncertain alignment.
These are separate runs. Coverage profiling does not time individual layers on the GPU.

## 2. Three patterns revealed by geometry

The sources are the existing `work/order/tri.bin` and the definition in `capture.h`.
There are 130 888 records in 43 frames, sampled every 32 presents with slow frame 974
added deliberately. The analysis uses recorded triangles without rasterizing them again.
Area is half the absolute XY determinant after TNL. The sample overrepresents the
largest effect.

### A. Large effects have nearly constant Z and cluster in a few draws

State 108 uses one texture, blending and LEQUAL with Z writes disabled. For 1229 and
1233 together there are **1581 triangles in 40 draws**, covering 31.41 Mpix.
Just 479 triangles larger than 16 384 px account for **83.69%** of the area.
Excluding frame 974 leaves 78.80%. Across all 1581 triangles, the range of the three
Z values is at most 0.000003815, about a quarter of a Z16 step. Only 284 have three
exactly equal Z values. Their proximity does not justify replacing them with one
value or assuming constant 1/w.

In frame 974, draw 101845 contains 142 triangles of object 1233 covering 8.313 Mpix,
or **10.57 screen areas**. The largest triangle covers 292.6 thousand px.
Meanwhile group 106, which includes models, has 1253 triangles. In frame 160 it had
2019 at 32.73 ms. Character count and animation cost in the game remain unknown.
For the ICD, blended area is a much better trigger for extra analysis.

### B. 7416 EQUAL triangles reuse earlier positions

For every state 76 record (one texture, blending, EQUAL with Z writes disabled),
I searched states 115 and 106 since the last Clear for the most recent exact match
of **all nine XYZ values in the same order and both scissor words**. Every record
matched. Moreover, for each draw, all the most recent matches came from one earlier draw.

| Object | Draws | Triangles | Matches in 115 / 106 | Area before clipping |
|---|---:|---:|---:|---:|
| 1028 | 330 | 3604 | 3470 / 134 | 15.27 Mpix |
| 1029 | 88 | 3812 | 645 / 3167 | 3.75 Mpix |

This supports position reuse and detection of successive material passes. The trace
lacks input indices, matrices, 1/w and Lock boundaries. The achievable hit rate before
TNL is unknown. Matching XYZ also cannot guarantee a depth write. Some fragments may
have failed the Z or alpha test, and `sqclip` may change the vertices later.
**Never remove EQUAL solely on a match.**

### C. Background exactly at Z=1 opens 35 of 43 frames

In state 115, all 1869 triangles with three equal Z values had Z=1 and texture pair
1092/1093. All form an initial run after the first Clear, totaling 37 draws and
9.724 Mpix, averaging 226 thousand px per frame over the entire sample. The remaining
38 323 triangles in this state had maximum vertex Z of 0.9998852 or less. Group 106
already includes 34 triangles within four Z16 steps of the upper bound. Detect state
and depth at each draw. Do not hard-code a division into sky and the rest of the scene.

## 3. Large effects. Preserve interpolation and reduce fragment count

**My first choice for a GPU-side implementation** is a set of disjoint scissor
rectangles for the original triangle, using existing registers 2C80h and 2C84h from
[08](08-3d-registers.md). The current `alphaclip` creates vertices, changing the points
where the chip starts interpolation. Rectangles preserve every original vertex word.
We still need to determine whether scissoring alone on the 9910 affects rounding,
LOD or the speed of traversal across clipped areas.

### Stage A. Clip only proven zeros, without a Z model

1. In `hwtex.c`, build an occupancy mask for each level in use during conversion to
   the actual format. At 64×64, one bit per texel costs 512 B, about 683 B for the
   full chain before alignment. For large textures, wait until there is evidence of
   need. Partial updates and changes to the palette, mipmaps or image version must
   invalidate dependent masks.
2. In `hw_tri`, after face culling and before `sq_tri`, reuse the computed area
   `abs(cc)/2`. Start with >16 384 px, one texture, `alphazero` conditions at
   threshold 0 and proof that the texture forces zero alpha. Exclude stencil, Z
   writes, dithering, offset, side effects, custom combiners and uncertain formats.
   Additive lights need a separate proof of zero RGB contribution as in `sqclip_ok`.
3. Start with one rectangle bounded by the application's scissor and the target.
   Next, consider 4–8 bands. Look for empty left and right ends in each. Merge
   adjacent matching bands. Leave small interior gaps to the GPU. Avoid splitting
   every triangle into hundreds of commands.
4. Estimate UV bounds using the `s/w`, `t/w` and `1/w` planes. With a positive
   denominator throughout the rectangle, the ratios reach their extrema at corners.
   Even a rectangle extending beyond the triangle gives a conservative bound on
   their intersection. Expand it for interpolation error and all filter samples.
   Keep the original when the denominator changes sign, becomes tiny or the margin
   is unknown. For repeat, include both sides of the seam. For clamp, include the
   edge and border color.
5. Reject a band only if its contribution is zero **at every reachable level**.
   Start with magnification without mipmaps. Then bound LOD using derivatives,
   allowing for bias, range and filter transitions. This matters for 1229 and 1233.
   Neither has zero alpha at 2×2 or 1×1. Without narrowing the reachable levels
   we cannot clip anything.
6. Emit bands as half-open intervals. Restore the scissor, Z state, register shadow
   and validity of previous strip/fan vertices. Restore full state across lists.
   Finish all bands for one triangle before the next so each pixel retains the
   original blend order.

A simpler implementation would use the existing eight half-planes in `gl/alphaclip.h`
solely to compute band boundaries. A full mask is worthwhile if it finds enough
additional empty area. The earlier local 16×16 hull alone did not speed up the demo.

### Stage B. Large layers often lie in front of the world

This is a **hypothesis**. We know the Z spread within a triangle and estimated
scene-wide rejection rates. We do not know how many large rectangles can be
classified without VRAM reads. The most useful proof would establish that **all**
samples pass Z. That is easier than proving complete occlusion.

* For a private Z16 buffer after a full Clear to 1, keep a lower bound in RAM on
  stored depth for each region, e.g. 64×64. That gives 192 regions per screen.
  Initialize each bound to the Clear value. For each potential write take the
  minimum of the current bound and the geometry's minimum Z rounded safely down.
  A superset of touched regions suffices. The triangle might fail Z, have holes
  or cover a single pixel. Lowering a bound too far only reduces opportunities.
* For LEQUAL without writes, if the effect's upper Z bound including margin falls
  below the buffer's lower bound, consider disabling Z reads in that region.
  Setting ALWAYS alone may still read memory. The existing diagnostic `zalways`
  enables ALWAYS when the application disables testing. If disabling Z changes
  interpolation on this chip, keep the normal test.
* The reverse approach requires an **upper** Z bound across the entire region.
  Lowering it requires guaranteed full coverage, e.g. the interior of a large
  opaque LEQUAL triangle with Z writes and no possible holes. Skip the region
  if the entire effect lies farther away. Always retain hardware testing at edges.
  Rectangle intersection alone proves nothing.
* Unknown writes, partial Clear, offset, target or version changes, CPU updates,
  swrast, other contexts and surface loss require conservative updates or
  invalidation. When sorting, use actual submission order. Thin triangles can
  have large errors in the Z equation. The `frontsort` margin cannot prove correctness.
* Sharing occluder information across many layers without Z writes improves the
  payoff. Cache rectangles with similar Z **bounds**, compare them with successive
  effects and merge only compatible neighbors. Keep original order and full Z testing
  wherever classification is uncertain.

Never use the sample grid from `overdraw.h` here. It can miss a thin occluder.
[Intel's Masked Occlusion Culling](https://github.com/GameTechDev/MaskedOcclusionCulling)
shows why coverage information must be separate from depth. That implementation
requires at least SSE2 and uses 1/w. Here we need bounds in window space after
DepthRange, including for orthographic projection.

### When do extra commands pay off?

Using the corrected `work/results/g5/diag/fill.txt`, I subtract 3642 µs for
`pusty` and divide by 8 × 640 × 480. See `f_fill` in
`tools/tecra/bench/glbench.c` for the test conditions.

| Case | ns/px | Interpretation |
|---|---:|---|
| add / q3add | 9.46 / 12.57 | Enabling a passing Z test without writes for ONE/ONE costs about 3.11 ns/px |
| addat | 6.78 | Alpha rejection still costs time. This variant uses MODULATE without Z |
| addz | 2.42 | Z rejection costs little relative to drawing |
| lm / q3 | 10.89 / 14.47 | Two textures without Z and with passing Z plus writes |

At 3.11 ns/px, one million guaranteed passes would make about 3.1 ms difference.
This gives a **rough scale for evaluating the idea**. ONE/ONE with a different
texture does not measure SRC_ALPHA / ONE_MINUS_SRC_ALPHA with `alphazero` active.
The 9.115 Mpix peak in the perspective profile already includes 2.106 Mpix rejected
by Z and an estimated 2.544 Mpix of texture zeros after Z. Avoid counting savings
twice. The remaining 4.1 Mpix of tested samples have no proof of zero contribution.
Better clipping alone cannot remove their cost.

A full single-texture triangle with no extras costs 1 + 3 × 7 = 22 words.
Two separate scissor writes cost another 4. At 23 ns/word from LISTTEST, fetch
alone costs about 0.60 µs per extra band. At 3.11 ns/px that is about 193 px
before CPU cost, triangle setup, Z changes, state restoration and loss of strip/fan
reuse. I would initially require several thousand skipped pixels per extra submission.
Never launch a separate list per band. In [05](05-testing-on-the-tecra.md) launch alone
cost about 7.1 µs. Use the existing path when savings are small.

### Why avoid automatically combining smoke into a single texture?

Successive SRC_ALPHA layers can be composed algebraically at infinite precision.
Here each step returns rounded RGB565, different layers pass Z and order matters.
Even identical textures and nearly identical Z values cannot justify merging.
The [lower-resolution particle technique from GPU Gems 3](https://developer.nvidia.com/gpugems/gpugems3/part-iv-image-effects/chapter-23-high-speed-screen-particles)
also requires reduced-resolution depth and final compositing. A general ICD can
receive particles, text or a fence with the same state. I would exclude this approach
and positive alpha thresholds from the compatibility profile.

## 4. Speeding up an ordinary frame

### Two ways to draw the background

**Simple approach.** Immediately after a full Clear to maximum Z16, triangles with
exactly constant Z=1, LEQUAL and Z writes leave depth unchanged. With stencil,
offset and other side effects disabled, try drawing them without testing or writing Z.
Stop at the first uncertain write. Confirm the Clear value and quantization of Z=1.
In particular, checking `ctx->Depth.Clear` alone tells us too little about the actual
surface. At 226 thousand px × 3.59 ns/px from the q3 versus lm difference, this
amounts to about 0.81 ms per frame in this sample before reordering.

**More interesting approach.** Cache only this initial run of background draws in RAM.
Submit nearer geometry immediately. Draw the background afterward with Z writes
disabled and EQUAL against 1, preserving its internal order. Until the background
draw, two conditions must hold for every pixel.

* If Z still equals Clear, no intervening operation may have changed the pixel's
  color or used its initial value.
* If Z is lower, the first successful write must have fully replaced the color
  independently of the background. Subsequent operations must never return Z to 1.

Initially allow only opaque full color and Z writes with a strict margin below 1.
Later, also allow EQUAL without Z writes if its range provably excludes 1. Such a pass
can succeed only where geometry already replaced the background. This can cross
some boundaries imposed by `frontsort` without reordering lights relative to the
geometry they illuminate. Use geometry after all modifications. Draw the background
**before** any potential tie, mask change, target read, resource change, Flush,
exhaustion of the current allocation or other uncertainty. Pin the textures, their
versions and space in the list.

These two approaches are mutually exclusive. `frontsort` already reorders some of the
same background. I would defer only when expecting substantial occlusion and a busy
GPU. When the chip is waiting for its first work, an early start may matter more.
First measure the number of background writes remaining **after** current sorting.

### Reuse material positions and keep color operations separate

Pass 1028 usually illuminates part of previously drawn geometry. In the public
[id Software renderer](https://github.com/id-Software/Quake-III-Arena/blob/master/code/renderer/tr_shade.c#L547-L570),
`ProjectDlightTexture` uses a subset of indices and EQUAL with ONE/ONE or DST_COLOR/ONE.
Fog may also use EQUAL. This illustrates the workload pattern. The public code
comes from a different version than Demo 1.11.

I would carry occlusion information across these operations. Suppose we have a safe
upper Z bound for the whole region in front of a surface and it lies strictly closer
than all surface samples. We can also skip the corresponding later EQUAL pass if
the bound holds until then, the area matches after clipping and there are no side
effects. If a surface merely failed LESS on a tie, a later EQUAL **can pass**.
Matching triangles alone proves too little. Avoid automatically merging the second
pass into the first on a third texture unit. Lighting uses the already quantized
destination color and may cover only some indices.

### Two other options for the world

1. **White areas of a lightmap.** During upload, record blocks which in GPU format
   return the exact identity for MODULATE. Consider a single texture unit when the
   UV range of an entire draw covers only these blocks. Check alpha, scale, filter,
   LOD levels, border and combiner rounding too. Replacing an arbitrary constant
   color with vertex color changes the order of multiplication. A trace without UV
   cannot reveal how often this applies. The GLBENCH difference between lm and lin1
   without Z is 4.28 ns/px. Even at that rate, saving 1 ms requires about 234 thousand
   eligible pixels. Low priority until we know the coverage.
2. **Separate memory streams.** An earlier trial with a single mipmapped texture
   in AGP gave times similar to VRAM. One combination remains open. Keep color,
   Z16 and one texture local, with the other texture in AGP. This might relieve
   local memory traffic during simultaneous writes. AGP competes with the list
   and CPU. Consider one large sequentially read texture first, then reverse the
   placement. There is no proof these reads run in parallel. With 6580 KiB of
   textures and zero evictions, a larger heap cannot explain this demo's result.
   In other games, AGP may primarily reduce resource transfers.

## 5. How Mesa, Trident and TNT handle vertex arrays

### New findings from two ICDs

The following virtual addresses come from local PE files and listings
`work/out6077/TRIDICDF.DLL.asm` and `work/outnv208/NV4OGL.DLL.asm`. I traced
extension names in the dispatch table through a jump in the thread context to
the tables copied during initialization. In both tables Lock is at offset 560h
from the start of the copied block.

| Item | Trident 6077 | NVIDIA 2.08 |
|---|---|---|
| glLockArraysEXT name entry | 690D1078 | 695CB080 |
| Lock / Unlock stubs | 6900B9B0 / 6900B9D0 | 6950B0F0 / 6950B110 |
| Context offsets | 19F0h / 19F4h | 1C20h / 1C24h |
| Table copy | 69011B13–29, from 690D2770 to +1470h | 6950BF45–67, from 695CEC08 to +16A0h |
| Lock / Unlock handlers | 6907BC90 / 6907BD40 | 6951F850 / 6951F910 |
| Flags and range fields | +DE0h, +DE8h, +DECh | +F18h, +F20h, +F24h |
| Range use in the draw path | 6907DF4C–7D, function at +E74h | 69521964–92, function at +FA8h |

**Confirmed by code.** Lock validates inputs, sets flag 4, saves the range and marks
a state change with mask 200h. When the conditions on bits 1 and 2 (masks 01h and
02h) hold, both ICDs call a function for the range and clear mask 02h. Drawing
follows. In Trident at 6907B132–154, flag 4 routes the range to 6907BBC0. The code
calculates capacity for 160 B per element, grows the allocation if needed and
initializes it in A0h steps.

**Likely interpretation.** This separates array preparation from successive uses.
The similarity does not establish what the 160 B hold, how many transforms it saves
or whether a particular application took that branch. It provides no evidence of
hardware T&L. Preparation on demand with invalidation is worth adopting. There is
no reason to copy the record size.

### Where Mesa can avoid repeated work

See the local sources under `work/ext/Mesa-7.8.2/src/mesa/` and our `gl/Makefile`.

* In `main/varray.c`, `_mesa_LockArraysEXT` saves LockFirst and LockCount and marks
  the arrays as changed. Unlock resets the range. Neither `vbo/` nor `tnl/` uses
  these fields to retain positions.
* `vbo/vbo_exec_array.c` forwards drawing to `draw_prims`. In `tnl/t_context.c`,
  `vbo_set_draw_func` sets this function. In `tnl/t_draw.c` the entry point
  `_tnl_vbo_draw_prims` determines index bounds if needed. Among other things,
  `_tnl_draw_prims` handles rebasing, splitting, mapping and binding inputs up to
  the highest adjusted index. It then calls `Driver.RunPipeline`.
* Our `gl/swctx.c` installs `hwtri_run_pipeline` at that point. By then we cannot
  avoid all the earlier work. In `tnl/t_vb_render.c`, building vertices for the VB
  precedes selection of the clipping handler.
* Mesa already generates SSE code. `tnl/t_vertex.c` chooses a known variant, a
  generator, an existing function or generic emission. `tnl/t_vertex_sse.c` checks
  XMM and SSE2 separately. The presence of `_tnl_generate_sse_emit` in
  `gl/build/tridgl.map` confirms the function is available. The game's actual
  selection remains unknown. First measure the share of the generic path.

| Option | Benefit | Cost and decision |
|---|---|---|
| Mesa with existing TNL | Proven state, list, clipping and swrast support | Keep as reference and fallback |
| Mesa with a TNL position cache | Can keep the same transform and clipping code | First choice for repeated passes |
| Mesa with custom `draw_prims` for simple batches | Bypasses some binding, unpacking and per-triangle function calls | Second step for CPU-bound batches |
| Separate MiniGL or full custom ICD | Fewer layers for a narrow API subset | Would require reimplementing state, errors, lists, extensions, sharing and path transitions. Unjustified for the project as a whole |
| Move to another Mesa version or Gallium | Different state and resource management | Requires a new Win98 port and revalidation. Adopt selected design ideas from [13](13-architecture-and-performance.md) |

In G0 with 2000 triangles in null mode and SSE, `q3` took 550 µs, `q3pass` 1125 µs,
`elts` 1076 µs and `imm` 2829 µs. A second pass still needs new attributes and
emission. Only part of the 575 µs difference is recoverable. The old 58.2 fps in
`nokick` at 1024×768 amounts to 17.18 ms for **the game, Mesa and ICD together**.
Removing Mesa would not save 17 ms. In G0, changing the extensions visible to the
game took null mode from 57.8 to 77.7 fps because the game switched from
`glArrayElement` to `glDrawElements`. Preserve this benefit in any frontend change.

### Implementation without forking all of OpenGL

1. **Per-context lock generation.** On successful Lock and Unlock in `main/varray.c`,
   update a generation counter and record the position descriptor at Lock. Comparing
   only pointer, first and count at Draw misses the case where a game unlocks,
   modifies the same buffer and locks the same range again between two Draws.
   Account for restoration of array state as well.
2. **Cache positions only.** Under [EXT_compiled_vertex_array](https://raw.githubusercontent.com/KhronosGroup/OpenGL-Registry/main/extensions/EXT/EXT_compiled_vertex_array.txt),
   reuse only positions enabled at Lock from the same source and within the locked
   range. In [id Software's generic pass](https://github.com/id-Software/Quake-III-Arena/blob/master/code/renderer/tr_shade.c#L1009-L1053),
   color and UV may be enabled only after Lock. Read them afresh for each Draw.
   Indices may also be entirely different.
3. **Keep the precise results.** In `run_vertex_stage` in `tnl/t_vb_vertex.c`,
   consider retaining TransformRaw results from the ModelProject matrix, clip masks
   and coordinates after division. Initially exclude EyeCoords requirements, user
   planes, programs and changes to matrices, projection mode, format, stride, source
   or base. The context owns the cache. Never retain pointers into a temporary VB.
   Recompute aggregate AND/OR masks for subsets. After rebasing or splitting, use
   the original index or fall back. Viewport or DepthRange changes require remapping
   to the screen. Never reuse old vertices generated during clipping.
4. **For large sparse ranges**, compute positions only for referenced indices and
   track validity per element. Keep a linear SSE loop for dense arrays. Limit buffer
   size and avoid allocation during Draw. Speculatively copying an entire array costs
   too much for a single pass. Ideally use persistent storage from the first calculation.
5. **Second entry before import.** After `_tnl_CreateContext`, register a custom
   function via `vbo_set_draw_func` in `swctx.c` and delegate to `_tnl_vbo_draw_prims`.
   Initially allow a single indexed GL_TRIANGLES draw with known client array formats,
   no object mapping, base or splitting, RENDER mode, existing hardware support,
   valid range and no clipping required. Check conditional rendering and every
   restriction **before the first submission**. Leave calls to the same entry from
   display lists and immediate mode to Mesa. If the origin is ambiguous, limit
   the entry to the array path in `vbo_exec_array.c`.

**What the second approach eliminates.** In `tnl/t_draw.c`, `_tnl_import_array`
expands RGBA from 4 bytes into 4 floats. Our `hwtri.c` requests `EMIT_4UB_4F_BGRA`.
The generator in `t_vertex_sse.c` reorders components, scales by 255 and packs with
SSE and MMX on CPUs without SSE2. When nothing modifies color along the way, integer
operations can swap R and B. For 1000 vertices this eliminates 16 kB of temporary
writes and the corresponding reads. Exclude lighting, pipeline color changes, flat
shading and vertex generation, among other cases. Preserve rounding results.
Similarly, `bind_indices` expands 8/16-bit indices to GLuint. It **already** uses
32-bit indices without a base directly.

Only after removing conversions would I consider assembly for a single tight loop
computing positions and masks or emitting dense batches. On Pentium III, keep a C
version, OS checks for XMM support and independence from SSE2. Keep arithmetic
order and reciprocal precision consistent across passes. Even a tiny Z discrepancy
with EQUAL can lose an entire light. With MMX, clear its state before using x87.

## 6. Responsibilities and work during waits

A shared C library for formats, surface descriptions and packet construction can
be linked separately into the ICD and HAL. Only a small amount of ownership,
generation and completion state needs dynamic sharing. I would keep GL state out
of the HAL and avoid crossing DLL boundaries for each Draw. In the portion of the
demo examined here the HAL already received no per-frame calls.

| Boundary | What should cross it |
|---|---|
| Mesa → ICD code | Validated inputs, state change mask and position validity range |
| TNL or custom entry → `hwtri.c` | Same screen positions and attributes, shared culling, scissor, mask and submission rules |
| `hwtri.c` → `hw.c` | Complete command words, reservation and resource version dependencies. Avoid copying small simple batches through a second queue |
| HAL ↔ ICD | Unambiguous ownership, list and surface generations, mode changes and handoff upon completion. Protect writes against AGP revocation as in [13](13-architecture-and-performance.md) |

Pass `new_state` along in `drv_update_state`. Continue notifying Mesa modules.
Invalidate the array descriptor, material, target region and rasterization state
independently. A CVA position change should not automatically rebuild texture
descriptors. Validate addresses, residency and contents even after changes outside
Mesa's mask. A new list still needs complete initial state.

### What the queue reveals under heavy load

The last section of the process-wide `q35-aclip.tridgl` profile shows 1377 list
handoffs to the worker, 29 launches by the worker and 1348 takebacks by the game.
Across 1378 intervals the averages were 17.800 ms in Clear, 17.794 in Flush,
17.705 in kickwait and 17.632 in xferwait. These times overlap substantially
because the calls nest. Excluding loading, the gap after SwapBuffers was 5.882 ms.
This uses a different denominator from the demo's 1345 timing intervals.

`tgl_list_cut_flip` closes the available space. After `tgl_list_take`, the next
space request may force the CPU to start the previous list. For applications with
genuinely independent work, consider **one sealed packet in RAM at the start of
the next batch**. This allows background and material analysis before the wait.
The previous list must be guaranteed to progress, resources must remain pinned,
and lack of space should trigger the usual flush. Avoid adding a whole frame to
the queue. If the GPU is continuously busy and fragment count stays the same,
moving the wait will not improve throughput.

In compliant mode, [glFlush](https://learn.microsoft.com/en-us/windows/win32/opengl/glflush)
must guarantee progress even if the program sends nothing more. Waiting until
SwapBuffers to hand work to a thread cannot guarantee that. Finish remains a full
barrier. Apply the same rule to readbacks, swrast transitions, GDI access and
ownership changes.

### An alternative for a compliant Finish

If the GPU really idles after presentation, prepare **a second private Z16 buffer**
with a common Clear value. At 1024×768 this costs 1.5 MiB. On the next full Clear
with precisely that value and format, swap the renderbuffer's physical backing.
Until then every read and write uses the old Z. If the application never requests
such a Clear, the speculative result remains invisible. Never clear the current
buffer prematurely.

Requirements include completed fill, full range and mask, no stencil or aliases,
updated addresses for swrast and hardware, preserved ordering when reusing the
old surface and invalidation on mode changes. Two color and two Z buffers at
1.5 MiB each plus 6580 KiB of textures total about 12.43 MiB before other
allocations, pitch and fragmentation. Under pressure the memory should be
immediately reclaimable once work completes. This is a lower priority. If the
current `earlyclear` already fits within geometry preparation time, savings are zero.

## 7. Decision sequence

1. **Correctness and accounting.** Separate standard Finish results from the
   experimental profile. Before expanding buffering, establish list ownership
   as in [13](13-architecture-and-performance.md). Future measurements need counters
   after clipping and submission for each blending group, plus extra words and
   state changes.
2. **Smoothness.** Start with one scissor and bands without changing vertices.
   Then try Z bounds. Compare full images and timings for identical scenes,
   including the 151 large effects and 68 intervals selected once from the
   baseline. If the scissor does not reduce rasterizer work, skipping whole
   triangles and draws remains an option.
3. **Average.** Measure remaining background area after frontsort and choose one
   of the two approaches. For EQUAL, count hits before clipping and measure
   remaining area after `sqclip`. Avoid summing estimates for the same pixel.
4. **CPU and other applications.** Start with CVA generation and state invalidation,
   then add a simple entry path without conversion. Retain full TNL and swrast.
   Evaluate transfer and synchronization costs separately for immediate mode,
   display lists, 2D and pbuffers. [Tibia](11-tibia.md) has a different workload.
5. **Acceptance criteria.** Require repeatable gains beyond a single demo and
   no image or timing regressions in scenes without large layers. Cover repeated
   Lock at the same address, changes to UV and indices, Z ties, scissor edges,
   DepthRange changes, stencil, mipmap updates, readback, mode changes and
   surface loss. Keep comparisons with windowed mode, DirectDraw and original D3D.

Current evidence cannot support a prediction of 35 fps at full quality with
correct Finish behavior. The strongest evidence favors reducing the area of
large effects and handling the background separately. Revisit replacing Mesa
only if, after bypassing repeated transforms, the remaining cost in its core
proves critical across several applications.
