# CyberBlade XP 9910 on Windows 98: where to recover performance and compatibility

15 Dec 2026 · Tecra 8200, revision 63h, 16 MiB · static analysis. Based on project sources and local Trident listings 6.50.6046 (Toshiba), 6.50.6077 (including ICD), and NVIDIA 2.08. DLL addresses are VAs for the given version; DRV addresses are segment and offset from listing. G denotes shared driver structure. **Certain from code** means the value choice and where it is used are visible. Correctness and timing on revision 63h can only be resolved by measurement. All times below come from earlier work in repository.

## Architectural decision

Keep the working display driver, mini-VDD, surface allocation, and support for modes, LCD, DOS, GDI, and video. Keep the two entry points required by system: DirectDraw/D3D HAL and OpenGL ICD. **Engine, memory, and mode-change access should be coordinated. Command generation should run on the caller's side.** This allows each path to be optimized separately and original D3D to remain available throughout development.

| Workload | What we know | Decision |
|---|---|---|
| DirectDraw, many small operations | DDTEST frame with 1 ms CPU fell from 3327 to 1663 µs after N1 queue | Keep MMIO and 2D queue. Extend safe format coverage |
| Windowed D3D | E1 reduced `vb` time from 9.7 to 6.7 ms and `tris` from 7.9 to 6.7 ms | First remove unnecessary barriers and state replay in window |
| Fullscreen D3D | In measured case DP2 cost 0.19 µs/triangle, about 15% of chip time | Own DP2 parser only for demonstrated issue. Time parallel to GPU does not directly translate to FPS |
| GL, pbuffer and 2D graphics | In Tibia menu, skipping some conversions and repeats reduced average from 632 to 46.55 ms | Expand image-version tracking and card-memory operations |
| GL, large 3D surfaces | HAL had no per-frame calls in tested demo. At 1024×768 screen copy alone could cost about 5.6 ms | First optimize presentation and pixel read/write count |

Sources and comparison conditions in [06](06-new-hal-mode.md), [09](09-opengl-performance-16bpp.md), and [11](11-tibia.md). None of these samples defines an average across a game set. Do not add CPU wait time to the GPU work it waited for.

## 1. Consider an ICD that works with factory HAL

In [07](07-opengl.md), escape `0x1100` was identified. Comparing both sides of the call now allows allocation protocol to be described. This is different from `0x1101`, which identifies the ICD for opengl32.

In `work/out/trid9910.drv.asm`, procedures `1000:B450` and `1000:B294` select a subfunction by first input word. G starts at DGROUP offset `652A`. 6077 ICD in `work/out6077/TRIDICDF.DLL.asm` calls ExtEscape with 44 B input and 4 B output. Table pointers refer to 6046.

| Subcode | 6046 DRV branch | Result | 6077 ICD caller |
|---|---|---|---|
| `64h` | `B303` | G+4C value, MMIO base | `69013620` |
| `67h` | `B34E` | G+56 address, start of flag words | `690132C0` |
| `69h` | `B397` | G+DD address, block describing list memory | `69013440` |
| `6Ch` | `B3BE` | G+88 address, work-signaling byte | `690134C0` |
| `6Dh` | `B426` | G+06 address | `690135B0` |

In 6077, G is at `67F6`, and DRV at `1000:BAF2` and `1000:BB3D` uses `684E` and `68D5`. These correspond to G+58 and G+DF. Subcode meanings are more stable than addresses inside DLL. Do not just shift all fields by two bytes.

**Allocation relationship.** At end of `B00BE56E`, HAL 6046 fills the block returned by `69h`. If R is returned address, R+0 contains pointer D to second descriptor (`B010C940` in 6046). R+4 and R+0C contain start and end of linear range; R+14 GPU start address. 6077 ICD at `69013690` reads these fields and saves D+1C as HWND location, if D exists. These are not two independent AGP allocations.

**Takeover.** At `69013780` and `690138D0`, ICD uses Win16 lock. Bit 18 of first flag word must be clear. Second requires bit 8; bits 6, 7, and 29 block access. ICD sets bit 29, writes HWND, and splits range into two halves of at most 4 MiB each, with 4 KiB margin. On release it clears bit and HWND. At next entry it checks IsWindow for orphaned owner. At `69011A28`, result selects between list sending (`6900F870`) and MMIO (`6900F1A0`).

**Correction to [06](06-new-hal-mode.md).** Bit 29 of second word has a documented OpenGL user here. Assigning both bits 7 and 29 to motion compensation is too broad. In 6046, bit 7 is linked to MC at `B00B310E`; bit 6 to D3D at `B00BF564` and `B00F219A`. Bit 29 condition appears in Lock `B00B4082`, Blt `B00BBDC2`, Flip `B00B3A5F`, and context handling `B00BF550` / `B00BF5DE`. In HAL 6077, Lock `B00B44A7` and Blt `B00BC26F` have a separate branch to `B00BF834`, which among other things polls `2370h`. In 6046, bypassing list path does not prove identical waiting behavior.

| Variant | Benefit | Limitation |
|---|---|---|
| Factory HAL + ICD through escape | Possible simple installation variant without ICD dependence on private HAL RVAs | Establish allocation validity after DriverInit, D3D/GDI transitions, engine return, mode loss, state restore |
| Thin proxy + shared access coordination | **Target variant**. Keeps N1, E1 option, and memory lifetime control | Handle version-specific dependencies in one place, fall back to original on mismatch |
| Entire D3D rewritten | Full control of state and queueing if original actually gets in the way | Highest compatibility cost. Does not remove rasterization or runtime T&L cost |

Do not combine both protocols. In `new` mode `orig_mmio` deliberately sets bit 18 outside D3D, so original ICD would refuse allocation. HWND itself can be reused. Bit 29 does not provide exclusivity against all engine users. MMIO path also needs coordinated access. Without confirmation, keep software path.

## 2. Concrete gap in current work split

In `hal/newhal.c:icd_lists`, HAL publishes buffer mask excluding original's current and next buffers. In `gl/hw.c:tgl_list_open`, ICD chooses first two available or splits one. It does not claim them in shared mask. `icd_contexts` is a counter. `owner` distinguishes HAL and ICD.

Following sequence follows from code and requires hardware confirmation:

1. Process A starts building list after leaving Win16Mutex. Process B can choose same addresses. Even with one OpenGL process, a new D3D context can take ring.
2. Process A continues writing words to AGP memory. `list_flush` pads list and performs WC barrier, only then checks `list_gen` under lock. This can prevent stale list from starting, but write into another owner's range has already happened.
3. Also, with logging enabled, `list_speed` writes 64 KiB to second segment. Minimum accepted length is 4096 DWORD, i.e. 16 KiB. This is a boundary-condition bug, with no evidence it has occurred on Tecra with such a small segment.

**Simplified design.** One shared device block and small C module compiled into both DLLs. Shared packet definitions, idle conditions, and formats. Each client builds its own commands. Shared decision occurs at range reservation, list start, owner change, and resource release. No new process, no HAL call per triangle, no GL-to-D3D translation.

| Track separately | Safe to reuse when |
|---|---|
| List range and author, process/context ID, and mode generation | Author has closed writes and GPU fetch completion is confirmed |
| Texture, target, Z, and palette used by batch | Corresponding engine work is complete, or a new memory version is used |
| Old screen page | Chip accepted switch and other users are excluded |
| Cached register state | Only while owner and generation remain continuous. After another client's work, send full required state |

These are logical validity intervals. Until a more precise completion signal exists, current waits for corresponding engines are confirmation. CPU counter alone does not say GPU work is complete.

Cheapest path is sequential write to exclusively allocated WC range. If HAL cannot guarantee exclusivity throughout writing, build complete packets in regular RAM. Only after revalidation under lock, copy closed batch to safe range, perform WC barrier, and start it. Protect the copy itself too. Reclaiming allocation must block new authors and wait for old ones to return without blocking their exit path. After mode loss, discard old addresses. Do not wait on application while holding Win16Mutex.

Current `agp_dioc` preserves IOCTL `8002h` result across DriverInit. This does not carve out a private ICD tail. Changing reported allocation size changes original buffer accounting. A private region can be considered available only after proving no overlap with full heap and lists after every initialization. Simpler to start with one list author per device.

Historically, WC write reached 588 MB/s; read about 16 MB/s ([09](09-opengl-performance-16bpp.md)). At that rate, reading 64 KiB would take about 4 ms. Do all corrections, comparisons, and reordering in RAM before publication. RAM → WC extra copy also costs time, so preserve direct-emission option.

## 3. Change texture model: preserve what GPU already has

### Two memories and multiple versions of same image

**Correction to [03](03-win98-driver-analysis.md) and [06](06-new-hal-mode.md).** G+10D is not a general AGP base. HAL 6046 at `B00BCE7D` shows FB + 16 MiB conditionally on G+5E bit 3. In 6077 this is G+10F at `B00BDC74`. DRV 6046 at `1008:DFA8–E055` handles an additional 16 MiB region dependent on P+543 and mask C0h. At `1008:E093–E0D5` a separate mask 02h, heap with flags 19h, and size P+547 appear. ICD 6077 at `69015DEF` and nearby also distinguishes addresses relative to extra base. On Tecra G+5E = 74E0h, bit 3 clear. There is no basis to infer working 2D copy to AGP for ReadPixels from `2128h` bits.

AGP textures, however, have their own encoding. [09](09-opengl-performance-16bpp.md) describes `B00C1350` and `B00C1650`, fields `2D0Ch` and `2D04h`, and historical 20 MiB texture allocation. Eight full 1:1 layers took 20.08 ms in VRAM and 19.97 ms in AGP; with mipmaps in another test, 3.34 and 3.36 ms. That means these scenes may benefit from **capacity and avoiding waits** even with similar sample rate.

Proposed policy applies to `gl/hwtex.c` and `gl/surf.c`.

1. Keep targets, Z, display image, and most-used textures in VRAM. Allow large, rare, and dynamic textures in separate `DDSCAPS_NONLOCALVIDMEM` heap, as in `tools/tecra/bench/d3dbench.c`. Current local `fpVidMem` checks in `surf.c` cannot do this. Establish CPU address, GPU address, alignment, and persistence after Restore separately. Do not borrow command-buffer space.
2. Today `tex_subimage2d` marks level, `tex_load` copies full rows of entire level, and `maybe_busy` can trigger `engine_sync`. Track changed rectangles. A 32×32 update in existing RGBA8 1024×512 is 4 KiB versus 2 MiB for whole level. Ratio 512 is in bytes. Merge regions or switch to full upload when there are many fragments.
3. If GPU is still reading previous version, write next version in free space and direct subsequent commands to it. Full replacement needs only new contents. Partial update also needs old contents outside changed region. Use RAM copy or another current version with change history. Otherwise, waiting is safer. Bound total versions by budget.
4. Address change invalidates ready packets; content change also invalidates alpha, corner, black-edge, and mipmap metadata. Keep canonical version available for swrast. [Restore](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-restore) recovers surface memory; application or driver must restore contents.

### Hardware pbuffer also with 16-bpp desktop

Most interesting case for GUI, 2D games, and render-to-texture. In `gl/hwtex.c:pb_copy`, CPU compares pixels and swaps R/B pixel by pixel. `mirror_rb` and `mirror_tex` remember one pair. In [11](11-tibia.md), 640×480 buffer updates only part of 1024×512 texture. Simply assigning both objects one address would corrupt rest of texture or a later read.

First useful variant is two 32-bit images in VRAM and ordered GPU copy of region, preserving Y orientation, alpha, pitch, and content outside region. Determine visibility of write to texture cache. Only with matching layout, full coverage, and no pixel transform can versions be shared until first write. If application copies previous image from texture and draws new one, separate source and target. CPU read, swrast, shared context, mip generation, and format change require current contents. Preserve existing RAM path if CPU transitions are frequent. Required result is specified by [glCopyTexSubImage2D](https://learn.microsoft.com/en-us/windows/win32/opengl/glcopytexsubimage2d).

### Use palette as lossless compression

`tex_load_ci` expands indices on CPU and reloads texture after palette change. Meanwhile both HALs contain procedures for loading two banks. Select via `2CBCh`, data through port `2CC0h`. In lists after selector, `7FB04330h` and groups of 16 words are visible. Decoder must distinguish port series from consecutive registers.

| Bank | Purpose | Listing locations |
|---|---|---|
| 0 and 1 | palettes; second selects 10000h; alpha preserved or forced to FFh | HAL 6046 `B00E1DCC`, `B00E312F`, `B00E35CD`. HAL 6077 `B00ED175`, `B00ED582` |
| 2 | fog table, 64 words | 6046, search for write of 20000h to 2CBCh |
| 3 | polygon pattern, 32 rows | 6046 `B00E1C9E`, `B00E303A`. ICD 6077 `6900F50D`, `690102A3` reverses row order |

First test real P8 indexed textures and palette animation. Then **detect exactly representable textures**. If after format selection all used levels together have no more than 256 distinct colors, try storing as indices. Stop upon color 257. A 256×256 texture takes 64 KiB indices plus 1 KiB palette instead of 256 KiB RGBA8 or 128 KiB 16-bit, before alignment. Especially useful for many objects sharing palette. Small, frequently changing textures with different palettes may lose.

Admission conditions are identical bit expansion, color filtering after palette lookup, alpha, mipmaps, two units, and bank changes. Until then, keep CPU expansion. Do not reduce color count.

## 4. Specific formats and states that avoid swrast fallback

### 3D target and alpha

HAL 6046 at `B00F7AB0` recognizes surface masks, builds field +53C, and writes `2C54h` at `B00E1A79`. ICD 6077 at `69014E90` distinguishes color and alpha bit count, then uses +2CF28 and +2CF30 at `6900F274` and `6900F238`. Paths agree for formats below except 4444, which in this comparison comes from ICD.

| Target | Constant part of 2C54h for ROP COPY, before adding pitch |
|---|---|
| X1R5G5B5 | `0C100000h` |
| R5G6B5 | `0C110000h` |
| A4R4G4B4 | `0C120000h` |
| A1R5G5B5 | `0C130000h` |
| X8R8G8B8 | `0C320000h` |
| A8R8G8B8 | `0C330000h` |

Code clears low 13 bits before inserting pitch. This is why the 16-bit description in [08](08-3d-registers.md) should be treated cautiously. Reject unverified pitch ≥8192 B. Masking a larger value would change row addressing.

**Blending.** ICD 6077 at `69014330` converts GL enums to +2CF14; write to `2C3Ch` is at `6900F435`. Source occupies upper 16 bits, destination lower. Additional confirmation comes from HAL 6077 tables `B0126688/B01266C0` used at `B00EB722/B00EB766`. 6046 tables `B010E28C/B010E2C4` at `B00E191E/B00E1962` differ.

| Factor | 6077 code | Common 6046 simplification for target without alpha |
|---|---|---|
| DST_ALPHA | `0C40h` | `4100h` |
| ONE_MINUS_DST_ALPHA | `4D40h` | `0000h` |
| SRC_ALPHA_SATURATE, source | `1500h` | `0100h` |

This corrects `2040h` hypothesis in [08](08-3d-registers.md) and assessment of HAL differences in [07](07-opengl.md). 6077 codes must be confirmed on 9910 rev. 63h, especially separate result for channel A.

In `gl/hwtri.c:eval_buffers`, today we allow only RGB565. First add XRGB8888 with presentation through verified DirectDraw path, then ARGB8888. In `surf.c`, both can use `MESA_FORMAT_ARGB8888`. Account for surface type and base format. Clear, channel masks, `blend_factor` rules, RGB and A equations, readback, `present_list`, and `present_flip` all change together. Simply enabling format in one place yields bad image. Two 1024×768×32 images and Z24S8 already use 9 MiB before alignment and other allocations. Another reason for AGP pool.

### Smaller compatibility gaps

- `eval_tex` uses `FFFFFFFFh` both for white and as missing-constant marker. A white constant on unit 0 and different one on unit 1 may be missed. Separate occupancy information. Then allow shared register if used channels of both constants match. Account for RGB argument reading alpha. This may also reduce swrast transitions.
- `build_tex_block` truncates chains beyond ten slots. Explicitly check whether removed levels are reachable for filter and LOD range. If needed, truncation changes output.
- For `F_LOGIC`, ICD 6077 at `69014E90` selects ROP via table `690D2048`. For some `F_POLY`, consider bank 3 for polygon stipple. Check pattern origin relative to window, masks, and Y inversion. These findings do not automatically solve antialiasing or all line modes.

## 5. What TNT actually does and what can be carried over

In `work/outnv208/`, compare three entry points in NVIDIA 2.08 driver.

| Listing | Trace | Inference |
|---|---|---|
| NV4DISP.DRV | `1000:0670–06F6` | Display component also knows command publication mechanism |
| NV4DD32.DLL | `B00B1756`, `B00B1776`, `B00B178D` | Queue position writes and reads. Separate polling at `B00B545F` is consistent with notification mechanism |
| NV4OGL.DLL | `69595AE0`, `69595BE0`, `69595C20` | ICD manages own command buffer, positions +40h and +44h, and wrapping via jump command |

PUT and GET interpretation matches [DMA pusher in envytools](https://github.com/envytools/envytools/blob/master/docs/hw/fifo/dma-pusher.rst). These locations do not imply shared physical buffer across clients or rasterization completion when GET reaches PUT. On Trident, we know list start via address, length, and start (`234Ch/2350h/2354h/2368h`). There is no evidence it is safe to append while running. In existing G5, transfer took 9.5 of 9.8 ms wait. Separating transfer end from drawing end left only about 0.3 ms difference.

**What to carry over to 9910.** Build ready, closed batches while GPU works. Choose size based on work cost and dependency boundaries. Submit first useful batch early when GPU is idle. While it works, merge tiny batches unless a read, owner change, required presentation, or starvation risk prevents it. Hundreds of bytes of screen-filling commands may cost more than many KiB of small triangles. `listkb` alone poorly describes workload. Use Blt dimensions, primitive count, and existing area estimates as signals. Do not add expensive per-pixel CPU analysis.

### Unusual lead in Trident's own HAL

In 6046 path `B00BD97E`, called from around EndScene `B00BDCAE`, contains repeated list starts at `B00BDA4D`, `B00BDAEB`, `B00BDBB3`, `B00BDC68`. Code shows area and addressing changes in AA, including variant for 512×384 quarters. Activation condition found for 640 does not prove second branch also runs on Tecra. Context field +294 is associated with this path. This is not evidence of hardware tiled rendering.

Our own use for this observation is **reusing a ready list fragment** with a few fields to patch in RAM. First state blocks for material, vertex format, target, and textures. Later repeatable 2D batches and GL display lists with known dependencies. Change only addresses, pitch, and rectangle if remaining contents truly stay constant. Keep ready screen-space vertices only when matrices, viewport, lighting, clipping, and input data match. Do not cache client-owned pointers. Resolve addresses again for each new resource generation. Do not replay a fragment with side effects such as Flip after an error.

Analogy is separate state objects and explicit work-submission boundaries in [Gallium](https://docs.mesa3d.org/gallium/context.html). Small C structs and functions suffice. Existing `build_tex_block` and register cache are a start. Next, reduce texture revalidation when unrelated state changes. [09](09-opengl-performance-16bpp.md) historically measured about 0.84 ms CPU/frame. With GPU bottleneck, CPU time recovered may remain invisible in FPS.

### Shorter vertices before assembly

ICD 6077 at `69013C8D–69013F04` conditionally selects vertex fields and perspective. In 6046 at `B00BCFFE`, different `2C00h` values are also visible in list and MMIO variants. There is no basis to treat bit 0 as universal accelerator. First define minimal attributes for each operation class. A flat rectangle without Z, textures, or interpolation could potentially use XY and constant color `2C90h`. Reducing record from five words to two saves 60% of bytes before state-change cost. Worthwhile for longer runs. Omit RHW only after proving equivalent interpolation, fog, clipping, and LOD.

In 6046, `B00F222E–225F` shows vertex-buffer path conditions; `B00F9D10` encodes step in bytes shifted by 9; `B00FA023–FA19A` associates second unit with `7FD5h`. Code partly corresponds to variants already tested in [12](12-tnl.md). Write of `10h` to `2F60h` also appears at context creation. Neither this nor `7FDx` packets prove chip transforms vertices. On 9910, keep T&L on CPU. If indexed fetch is confirmed, gain mainly concerns volume of geometry resent.

### Where handwritten assembly makes sense

In NV4DD32 at `B00E25B0`, see 64 B block copies choosing MOVAPS/MOVUPS based on alignment. NV4OGL at `695BC67F–695BC6FC` performs packed SSE operations on vector components. These are different problems. Project `gl/Makefile` already enables Mesa's specialized x86 modules. Historical global compiler-flag change in [09](09-opengl-performance-16bpp.md) showed no breakthrough.

| Candidate | Condition for value and correctness |
|---|---|
| MMX for R/B swap, color packing, alpha test over contiguous RAM | Only if copy cannot be removed. Compare full blocks, separate tail, EMMS before returning to x87 |
| Specialized emission for common vertex layouts | Select function once per batch. Combine fetch, packing, and write without temporary record; preserve rounding and clipping |
| SSE for block transforms and large copies | Only after checking CPU and system XMM support. Pentium III lacks SSE2. Keep C for small and unaligned data |
| WC writes | Full sequential blocks, no readback. Ordering before MMIO start is required. Do not assume MOVNT beats ordinary write to already configured WC |

For P6 context see [Intel optimization manual](https://download.intel.com/design/PentiumII/manuals/24512701.pdf). I would not rewrite context handling, DP2 parser, locks, LRU, or wait procedures in ASM. If a loop consumes 10% of critical time, doubling its speed shortens frame by 5%. Removing synchronization may also remove waiting on both sides of call.

## 6. Compatibility is a condition for fast paths

### DirectDraw, GDI, and D3D

In 6046 at `B00BC43C` and `B00BC78F`, format for `2124h` depends on table `B010D0FC`, indexed by bpp divided by eight. Codes for 8, 16, 24, and 32 bpp are 0, 1, 0, and 2, respectively. At 24 bpp, X coordinate and width are separately converted to bytes. This gives a concrete entry point for 8-bit games and 32-bit desktop. Start with 1:1 copies and fills, then keys, ranges, overlap, and ROP. In `hal/newhal.c`, changing only `surf_reg` is insufficient. `impl_blt` hardcodes 16-bpp format, color masking, and key replication. Even at equal bpp, distinguish 555/565 masks, alpha, and palette compatibility. For unusual formats, overlays, FourCC, scaling, and uncertain copy direction, retain original handling.

When surface is busy, `impl_lock` waits without local distinction for DONOTWAIT. `new_quiesce` loses `eng_drain` error; after timeout `new_yield_icd` records owner change; and after `eng_ready` fails, `impl_blt` may hand chip to original. Separate three outcomes. In nonblocking mode, busy must return to caller; allowed wait can end in success; timeout must stop further writes and recover known state. Trace which flags Windows 98 runtime handles and which reach HAL. Reference behavior visible to caller is documented for [Lock](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-lock) and [Blt](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-blt).

E1 sets context +284 in window as for fullscreen. Useful diagnostic clue, but this field changes barriers and state replay together. Keep switch to understand transitions between two contexts, GDI, window movement, target change, and surface loss. Original HAL should own all state for its context. Own DP2 makes sense if we can take over all dependencies, handle errors, opcodes, and valid resume offset per [DrawPrimitives2](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/nc-d3dhal-lpd3dhal_drawprimitives2cb) contract. Returning half the stream to original after changing state only in our copy risks rendering with different textures or masks. Optimize closed batches whose full semantics are known.

### OpenGL presentation and synchronization

- [glFinish](https://learn.microsoft.com/en-us/windows/win32/opengl/glfinish) requires work completion. [glFlush](https://learn.microsoft.com/en-us/windows/win32/opengl/glflush) requires progress within finite time even if program never calls SwapBuffers again. In `gl/hwtri.c`, `lazyfinish` option tries to start a list on idle GPU in both cases. Consider implementing correct asynchronous Flush separately. If chip is busy, pass closed batch to existing thread mechanism in `gl/hw.c` or send synchronously. Finish must also join work already handed to thread.
- After a later rectangle fails, `gl/surf.c:present_list` can return success with part of window missing. Before emission, check whole region and reserve space. After partial emission, first establish result of sent work and region validity. On position change or occlusion, do not use stale rectangle list for delayed desktop write.
- In fullscreen, keep Flip only with verified image takeover and return to GDI. Check content preservation requirements after swap. In [09](09-opengl-performance-16bpp.md), without `lazyfinish`, removing copy in diagnostic run changed 23.4 to 23.7 FPS. 5.6 ms estimate was work while GPU busy. It does not promise 5.6 ms gain with correct Finish.

### When fill itself is the limit

For 3D scenes, consider **removing whole unnecessary operations** before list construction. For example, two consecutive Clear calls on same area can reduce to last one for fully replaced channels if nobody could observe first result. Also applies to our own runs of opaque 2D copies into private buffer. Exclude source reads, aliases, masks, keys, ROP dependence on destination, Z, stencil, CPU reads, and owner changes. Safer first version handles only adjacent operations. Do not delay existing `earlyclear` when GPU is idle.

Another option is conservative CPU rejection of large occluded groups. [Masked Software Occlusion Culling](https://fileadmin.cs.lth.se/graphics/research/papers/2016/culling/) shows a hierarchical depth method. On Pentium III without modern SIMD, cost may exceed savings. Driver also sees less object information than game engine. Consider only large batches with proof of full coverage and strict depth advantage, with margins for Z16 and edge rules. Exclude side effects, ties, mask changes, stencil, and translucent occluders. First use existing knowledge of empty texture regions while preserving filter and LOD. Full Z prepass and repeating all geometry per tile add work exactly where bandwidth is scarce.

## 7. Decision order

| Priority | Action | Evidence of future benefit |
|---|---|---|
| 0 | Separate ownership of range, engine, and image. Harden timeouts, presentation, and Flush/Finish | Two GL processes, GL with D3D, GDI, surface loss, Alt+Tab, DOS return without errors or dead waits |
| 1 | Preserve N1 and original D3D. Support 8/32-bit copies and fills, safe GL states, XRGB target | More working applications, fewer fallbacks to original and swrast, correct palettes, masks, Lock, and Flip |
| 2 | Update regions, version dynamic textures, separate VRAM and AGP | Fewer bytes and stalls on updates, fewer evictions/reloads under 16 MiB pressure |
| 3 | ARGB and pbuffer in VRAM, P8, shorter records and state blocks | Fewer CPU reads, fewer commands, correct partial copies and bank switching |
| 4 | Consider ICD with factory HAL only, then selective ASM or custom D3D | Simpler installation or measurable critical-path gain with full compatibility |

Future comparisons should separate 8-bit games, DirectDraw with keys and frequent Lock, D3D with many state changes, GL with small batches, fill-limited GL, pbuffer, windowed programs, and workloads exceeding VRAM. Report correctness, input latency, median and p95/p99 frame times, CPU wait time, update bytes, and fallbacks to software separately. References are original and current driver in compatible mode, with same quality, synchronization, and depth. Report options that violate API semantics separately.
