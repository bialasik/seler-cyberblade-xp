# CyberBlade XP 9910 — combined priorities

16.12.2026 · Synthesis of [13 — architecture and performance](13-architecture-and-performance.md)
and [14 — OpenGL, Mesa and frame time](14-opengl-mesa-and-frame-time.md).
The final column identifies the document and section. No new tests.

**Update 19.12.2026.** See [27 — performance plan](27-performance-plan.md) for code
verification, corrections and implementation steps. The main correction in P0 concerns
the texture color constant rather than the border. Documents 24–26 close task 23.

**Priority estimates how likely a change is to reduce frame time for the stated
workload while preserving image quality and compatibility.** P1 means high, P2
moderate, P3 low or weakly supported. These are qualitative estimates. Potential
indicates how much a successful change might save. Stronger evidence comes first
within each group.

| Goal | Order after securing P0 |
|---|---|
| OpenGL 1024×768, explosions and overlapping effects | 06 → 09 → 10 |
| OpenGL 1024×768, game-wide average | 07 → 08 → 10 → 16 |
| Many models, small batches and CPU bottlenecks | 05 → 11 → 26 → 12 → 13 |
| Dynamic textures, GUI, pbuffer | 01 → 04 → 14 → 15 |
| DirectDraw and D3D | 02 → 03 → 13 |

## P0. Prerequisites for safe optimization

Implement each prerequisite before the change that depends on it. It may have no FPS benefit alone.

- **HAL and ICD responsibilities.** Keep the display driver, mini-VDD, GDI, DOS,
  video, N1, original D3D and Mesa. Link shared C code for formats, surfaces and
  packets into both components. Build commands on the caller's side. Share control
  over the engine, memory and mode changes. [13 §1–2, 14 §6]
- **Ownership.** One list writer per device. Protect the range from revocation
  during writes. Distinguish list fetch completion, resource use completion and
  display switching. Check generations after mode changes and Restore. Use sequential
  WC writes with a barrier. Without exclusive access, prepare in RAM and copy under
  protection. Restore full state after another owner. Distinguish DONOTWAIT,
  waiting and timeout. [13 §2, §6]
- **Presentation.** Check the entire window region before submission. Allow Flip
  only with proper takeover and return to GDI. Guarantee asynchronous Flush progress
  without another SwapBuffers, full Finish and synchronization for reads, swrast
  and ownership changes. Track lazyfinish results separately. [13 §6, 14 §6]
- **Format correctness.** Distinguish a white border from no border. Check RGB
  alpha, reachability of mipmaps beyond ten slots, pitch, masks and blend factors
  for targets with and without alpha. [13 §4]

## P1. High likelihood in the right workload

| ID | Change | Potential and evidence | Source |
|---|---|---|---|
| 01 | Update only changed texture rectangles. Merge regions, version busy images, preserve the rest of the level and invalidate metadata | High for frequent updates. Example of 4 KiB instead of 2 MiB and a chance to avoid waiting | 13 §3 |
| 02 | Extend the N1 queue and MMIO to 1:1 copies and fills at 8/32 bpp, then color keys, overlap and ROP. Account for palettes and masks | High in 2D. N1 reduced DDTEST from 3327 to 1663 µs. New formats remain unmeasured | 13 §6–7 |
| 03 | Remove redundant windowed D3D barriers. Separate synchronization from state restoration in E1 | High in windows. E1 cut vb from 9.7 to 6.7 ms. Check GDI and multiple contexts before generalizing | 13 §6 |
| 04 | Reduce swrast and VRAM reads. Start with XRGB8888 and 555, then ARGB8888, 1555 and 4444 targets. Accelerate supported logic operations and polygon stipple | High where one unsupported state forces a CPU fallback | 13 §4 |
| 05 | Cache positions, masks and division results in TNL within one LockArraysEXT generation. For sparse ranges compute only referenced indices | Moderate across repeated CPU passes. 7416 XYZ repeats after TNL. Pre-TNL hits unknown. Reread indices, color and UV | 14 §2, §5 |

## P2. Moderate likelihood, including the biggest opportunities at 1024×768

| ID | Change | Potential and constraint | Source |
|---|---|---|---|
| 06 | Skip zero alpha or RGB contributions. Start with one scissor from the existing hull, then disjoint bands and per-mip masks. Preserve vertices, filter, LOD and order | High in the worst scenes. 479 large triangles accounted for 83.69% of the two textures' area in the trace. Scissor cost unknown | 14 §2–3 |
| 07 | After full Clear, draw the Z=1 background without Z or defer it to EQUAL without writes. Allow only proven full replacements and safe EQUAL passes in between | Moderate. 35 of 43 frames. Mutually exclusive alternatives, some work already eliminated by frontsort | 14 §4 |
| 08 | Conservatively sort opaque groups front to back. Preserve Z16 ties and dependencies between passes | Low to moderate. Experiment gave 36.70 → 35.86 ms. Full image agreement remains open | 14 §1, §4 |
| 09 | Maintain regional lower Z bounds in RAM. Try disabling Z testing for guaranteed LEQUAL passes without writes | High for close effects. Coverage and Z read cost in this state unknown | 14 §3 |
| 10 | Maintain upper Z bounds under guaranteed full coverage. Skip occluded groups, bands and matching later EQUAL passes | High with overlap. Requires strict depth separation and cheap classification. Matching XYZ alone is insufficient | 13 §6, 14 §3–4 |
| 11 | Forward new_state and validate arrays, material, target and rasterization separately. Cache state blocks and repeated batches in RAM | Low to moderate with many Draw calls. Resolve addresses and resource generations again | 13 §5, 14 §6 |
| 26 | Custom loop over contiguous indexed GL_TRIANGLES runs after TNL via PrimTabElts. Select a C variant once per VB | Low to moderate when CPU-bound. Mesa retains clipping. Narrower change than 12 | [16 §1–3](16-tnt-geometry-submission.md) |
| 12 | Custom draw_prims before Mesa import for simple batches. Skip RGBA → float → BGRA conversion and index expansion. Share emission with TNL | Moderate when CPU-bound. Decide on Mesa fallback before the first command | 14 §5 |
| 13 | Select vertex format and function once per batch. Combine fetch, packing and writes. Consider XY and constant color for simple 2D | Moderate with high list volume. Omitting RHW requires matching interpolation and LOD | 13 §5 |
| 14 | Hardware ARGB pbuffer in VRAM even on a 16 bpp desktop. GPU copies and sharing of matching images until first write | High for render-to-texture. Keep images current for partial copies, reads and swrast | 13 §3 |
| 15 | Separate AGP texture pool for large, infrequently used and dynamic resources. Keep hot textures, targets and Z local | High under 16 MiB pressure. No texture evictions in this demo | 13 §3 |
| 16 | Size closed batches by area and work cost. Submit early on idle GPU, merge when busy. Prepare at most one more packet in RAM | Moderate with GPU idle gaps. Moving waits alone cannot help a continuously busy GPU | 13 §5, 14 §6 |
| 17 | Support native P8 and animated palettes in two banks. Later detect textures with at most 256 colors across all levels combined | Moderate with shared palettes. Requires identical filtering, alpha and bit expansion | 13 §3 |

## P3. Revisit after confirming a specific bottleneck

| ID | Change | When to revisit | Source |
|---|---|---|---|
| 18 | Skip a neutral second MODULATE unit over white lightmap areas | Large coverage and identical samples and rounding | 14 §4 |
| 19 | Place one texture in AGP and one in VRAM with local color and Z | When parallel reads outweigh contention with lists | 14 §4 |
| 20 | Eliminate fully overwritten clears and private 2D copies | Frequent full overwrites without reads or side effects. Rare in demo001 | 13 §6 |
| 21 | Speculatively prepare a second private Z16 buffer and switch only on a matching full Clear | GPU idle after correct Finish, earlyclear fails to hide the cost and 1.5 MiB is available | 14 §6 |
| 22 | Selective SSE for transforms, masks and large copies, MMX for packing, R/B swapping and alpha | After eliminating conversions and checking Mesa's generator. Keep C, Z precision, XMM support and EMMS | 13 §5, 14 §5 |
| 23 | Indexed geometry fetch by GPU | Only after confirming 9910 support. No proof of hardware T&L | 13 §5 |
| 24 | ICD with factory HAL via ExtEscape 1100h | Mainly for easier installation. Requires safe allocations and synchronization | 13 §1–2 |
| 25 | Custom D3D DP2 parser for closed batches | Only with substantial critical-path cost. Requires complete state, error and resume handling | 13 §6 |

## Selection criteria

Compare mean, p95, p99, the same slow scenes and full images. Separate CPU work from
GPU waits. For 06–10 count area after all optimizations and extra list words. For
05 and 12 count hits before TNL. Also test windowed and full-screen modes, other games,
mode changes and surface loss. Avoid adding savings for the same pixels or wait time.

**Outside the compatibility plan** are wholesale replacement of Mesa by MiniGL or
Gallium, a full Z prepass, replaying the scene per tile, reducing effect resolution,
merging RGB565 layers, a positive alpha threshold and weakening Finish. At 1024×768
with standard Finish and Flip, reaching 35 fps required about 13.45 ms of savings.
The experimental 6.91 ms figure applies to a different configuration.
