# TNT 2.08 — speeding up geometry emission in our ICD

16.12.2026 · Static analysis. VAs refer to local `work/outnv208/NV4OGL.DLL.asm`, except final DirectDraw item. Supplements [14 §5](14-opengl-mesa-and-frame-time.md). No new measurements.

**First CPU choice is replacing one Mesa post-TNL function-table entry.** Preserve its transforms, clipping, and SSE packing while reducing per-triangle handling cost. This postpones riskier change at `draw_prims` input and lets us evaluate its value separately.

## 1. TNT caches function for a batch

Two levels of selection are visible. After state change driver may install a function that selects variant. First use replaces it with final address. When returning to earlier state, ready variant can be found in small cache.

| VA | Finding from listing |
|---|---|
| 69521421–3B, 695214F3–506 | Read `__GL_DISABLE_OG_DRAWVERTEXES`. Select between 6951EAF0 and 6951FC90 in field +F6Ch |
| 6952199B, 69521749 | Call by primitive type through table at +F58h. +F6Ch is slot 5, GL_TRIANGLE_STRIP. Slot 4, GL_TRIANGLES, initially points to 69520AB0 |
| 6951EAF0–EB26 | After calling 6957A6D0, writes returned address to +F6Ch and immediately calls it |
| 6957A6D0–A7B6, 6957A85E, 6957CDE0–CDF7 | Key from flags and +F38h. Hit skips code generation. Miss creates procedure with clipping handler reference 6951FB40. Returns buffer start |
| 6950C93C–946, 695A0200, 695A0240–02FF | Observed configuration has 10 entries, 1024 B per code and separate FBC h (4028 B) record per entry |
| 695A0360–043E | Two compared words, empty entry marked −1, hit moved to front and last replaced. Separate switch `__GL_DISABLE_OG_CACHE` |

Important limitation: identified generator concerns triangle strip. Its presence does not prove use for GL_TRIANGLES or that it would handle most geometry in tested game.

**What to carry over.** Several precompiled C functions. Select once per batch based on actual vertex layout, cull, polygon mode, and active optimizations. Keep pointer in context. Separate function validity from validity of texture, VB, and list addresses. Texture change with same layout may preserve function but still requires state validation. Initially a selection table is enough; no JIT or LRU.

## 2. Smallest change in our Mesa

Paths below refer to `work/ext/Mesa-7.8.2/src/mesa/tnl/`.

1. In `gl/hwtri.c:install`, current ICD assigns `_tnl_render_tab_elts`. Make a **private copy** of table per context, preserve all entries, and change only `PrimTabElts[GL_TRIANGLES]`. Restore it after returning from swrast. Do not edit Mesa global table.
2. In `hw_start`, after `hw_install_attrs` and setting frontsort, select variant for current VB. Start with full triangles, two textures, 9 words per vertex, no extra attributes, sorting, offset, custom vertex order, or coverage profiler. Then consider one texture, 7 words, no sqclip and alphaclip.
3. `t_vb_render.c:275–325` does Start and BuildVertices before selecting table. Function receives **start and exclusive end**. Parameter named `count` is `start + length` here. Respect nonzero start and skip incomplete tail per `t_vb_rendertmp.h`.
4. In loop, fetch hardware context, VB base and stride, indices, and fixed state once. Call shared emission code directly with fixed vertex length. Preserve backface rejection, notifications, program-to-GPU transition, strips/fans, and room check. Re-fetch list pointer after segment change. Do not reuse indices across VBs.
5. If variant is ineligible, use **original** Mesa function for that range before sending its first triangle. After emission begins, do not repeat already drawn portion, especially with blending.

**Most interesting detail.** When `VB->ClipOrMask` is nonzero, Mesa in `clip_elt_triangles` (lines 148–183) still passes whole segments inside view to same slot with flags zero. Boundary triangles are handled separately. There is no need to disable fast function for whole VB because one triangle intersects screen edge. Also do not confuse segment start with new Draw.

Limit of this change is precise. `t_vertex.c:_tnl_build_vertices` still builds data for whole range. Gain may come from fewer indirect calls and branches in `hw_tri`. Color and index conversion remain separate task 12. Earlier result from [14](14-opengl-mesa-and-frame-time.md) shows fragment costs remain more important at 1024×768.

## 3. How TNT handles exceptions and index ranges

- **Three paths.** In ordinary GL_TRIANGLES at 69520C01–2F and strips at 6951FE9A–CB, mask 1FFF0000h occurs. If bitwise sum lacks bits, drawing proceeds through +2588h. Shared bit among all three vertices allows triangle rejection. Others go to 6951FB40. Mesa already performs analogous split. Repeating it in ICD for returned segments is unnecessary.
- **On-demand completion.** 6951FB48–FC1E checks flag 20h separately for each vertex. If missing, may recalculate index through 6951FC30 and calls +FB4h. At 6951F3C7, 6951F690 is assigned there; it schedules one element. This supports separate validity markers for position and other data. Full flag meaning is unknown. For our CVA preserve position result, but before clipping interpolation ensure colors and UVs for both endpoints are current.
- **Two fetch methods.** 6951F620–677 calls +FA8h once for continuous range, and once per element for index array. Also 695218D4–195C expands 8/16-bit indices to temporary 32-bit values and passes 32-bit without copy. Custom input before TNL could skip this for short indices. For sparse subset, preserve result for repeated indices.
- **Second code-cache key.** 6951F790–836 sets +F38h from buffer base and first index, with 160 B stride. Combined with 6957A6DF this explains why flags alone are not sufficient for cache hit. In our code pass current base as argument. Invalidate data version after Unlock even at same address.

## 4. Copies and textures

In `NV4DD32.DLL.asm`, B00E25BF–25DC skips expanded path for lengths below 32 B; below 128 B an extra condition applies. B00E2681–2818 splits 64 B blocks, tests alignment of both addresses independently, and selects SSE, MMX with EMMS, or ordinary variant. Those thresholds belong to that implementation. For task 01, first combine rectangle rows into one transfer when both strides equal copied byte count and format is identical. With different strides, select procedure by **row length** and alignment changes. Keep separate rules for RAM and WC writes.

In ICD at 6958F437, 6958F482, 6958F4CD, and 6958F529, reads of TexStagingBufferSize, TexStagingBufferMultSize, TexMemorySpaceEnables, and TexturePrecache settings are visible. Reading option does not prove extra buffer use or concurrent transfer. I do not raise AGP priority based on this alone.
