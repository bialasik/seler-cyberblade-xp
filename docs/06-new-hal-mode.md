# `new` mode: custom HAL project on the original driver

Status as of 12 Dec 2026. Based on code analysis (`docs/03`) and Tecra measurements (`docs/05`). Confidence labels follow other documents: certain / probable / to check on hardware.

## Goal and principle

The proxy's `new` mode (`hal/proxy.c`, `C:\TRIDTEST\HAL.INI`: `mode=new`) replaces, one by one, original HAL callbacks that control the chip. The original handles the rest:

| Remains in original | Handled by our code |
| --- | --- |
| `DriverInit`: fills G (including G+0x10D), AGP allocation through mini-VDD (IOCTL 0x8002), builds `DDHALINFO` and callback tables | Blt, Lock, GetBltStatus, Flip, GetFlipStatus (N1 stage) |
| video and AGP heaps, CreateSurface, CanCreateSurface, DestroySurface, CreateSurfaceEx, GetAvailDriverMemory | custom command list ring (N2 stage) |
| caps, texture formats, `GetDriverInfo` | ContextCreate, ContextDestroy, `DrawPrimitives2` and remaining Direct3D (N3 stage) |
| overlays, cursor, `.drv` and mini-VDD unchanged | |

Principles:

1. **Our own code.** Implement from register and behavior descriptions in `docs/03`, written in our own words. No Trident code in repository in any form (policy in CLAUDE.md).
2. **Measure every step against original.** `new` mode inherits wrappers from `measure`: same counters (`tecractl.py stats`) and events (`watch`, `calls`, `trace`). Compare timings and captures with original using same programs (`DDTEST`, `D3DBENCH`).
3. **Every replacement can be disabled without rebuilding.** `HAL.INI` will have `[new]` section with a switch for each group (e.g. `blt=1`, `lock=1`, `flip=1`). Setting a switch to 0 restores wrapped original; all zero gives `measure` mode. This lets us isolate hangs one at a time without compiling.
4. **Dependence on original internals is temporary and checked.** N1 and N2 need to know when original is working with chip, so they read a few variables at fixed addresses. Before enabling `new`, proxy compares image size and timestamp from loaded `tri9910o.dll` PE header against Toshiba package version 6.50.6046. On mismatch it behaves as `measure` and logs it. After N3, this dependence disappears: original no longer touches chip after `DriverInit`.
5. **Anything we cannot handle is passed to original,** but only after our chip work has finished (see “One engine owner” below). This includes e.g. stretched Blt, ROPs other than copy and fill, FourCC surfaces, and copies from system memory.

## What original does today (design baseline)

Supplements `docs/03` with details needed for replacement. Addresses refer to HAL 6.50.6046.

**Operating mode.** Command lists require AGP allocation (G+0x5A bit 8), `AGPCmdListOff` clear (G+0x56 bit 18), and bits 7 and 29 of G+0x5A clear. Bit 7 is related to motion compensation. Equivalent of bit 29 in 6077 is set by ICD when taking over list ([13](13-architecture-and-performance.md)). Tecra measurements confirmed an active transfer in 0x2370.

**Blt (0xB00BBD90).**

- Handles color fill (`DDBLT_COLORFILL`, `DDBLT_DEPTHFILL`) and ROP copy (`DDBLT_ROP`), including source and destination color keys (`DDBLT_KEYSRCOVERRIDE`, `DDBLT_KEYDESTOVERRIDE`). Other cases return “not handled” (certain).
- Copy from system memory to video memory uses separate function (0xB00BBB30), after fully draining pipeline.
- Size comes from destination rectangle, so it does not stretch (certain).
- **In command list mode writes 2D engine registers to current command-list buffer as write packets**, instead of programming through MMIO (certain). This corrects earlier description in `docs/03`.
- Without a D3D context, and also with a windowed context (+0x284 = 0), closes buffer after every blit. Starts next buffer only when previous transfer has ended, and waits for chip idle first (0xB00BE9A4). In practice at most one blit is in flight and CPU waits for previous one (certain as to code, consistent with `DDTEST`: callback lasts as long as blit).
- With windowed context, also drains entire pipeline before blit, unless blit uses color key (certain).
- **Encoding** (certain from code):
  - 0x2150 and 0x2154 encode offset from framebuffer start (G+0x20) / 16 and pitch / 16 << 22. Surfaces in optional “dual port” area (G+0x5E bit 3, address ≥ G+0x10D) use offset from G+0x10D and extra bits in 0x2128 (bits 0–1 for copy, value 3 for fill).
  - 0x2128: base 4; 0x1000 source key (value in 0x2130), 0x10000 destination key (value in 0x2134), 0x4000 fill.
  - 0x2124: byte 0 = 1 for copy, 2 for fill; byte 1 = format code from table by bpp; byte 3 = ROP (`dwROP` for copy, 0xF0 for fill); bit 16 and bit 17 depend on global settings.
  - Fill color goes to 0x2158 and 0x215C gets 0xFFFF.
  - At 24 bpp, X coordinates and width are multiplied by 3.
- **Original does not set direction bits for overlapping rectangles** (certain from code). Either chip chooses direction itself, or a copy within one surface in wrong direction corrupts image. Check on hardware (`DDTEST`).
- **Extra 1×1 blits.** After every fill, and after copy only if D3D context exists, original repeats command twice at 1×1 size (certain from code). Probably a pipeline bug workaround. Whether needed without D3D needs hardware test.
- Sets G+0x88 busy byte to 0xFF while working. If G+0x56 bit 0 (Windows in background) or bit 10 (DOS VGA memory), Blt does nothing and returns “handled, DD_OK.”

**Lock (0xB00B405E).**

- G+0x56 bit 0 returns `DDERR_SURFACELOST`. G+0x56 bit 10 returns `DDERR_WASSTILLDRAWING`.
- Then always drains pipeline, regardless of surface:
  - list mode: close, start pending buffers, wait for idle twice, finally wait for 0x2120 bit 2;
  - MMIO mode: wait for 0x2800 bit 31, then bit 0.
- Also checks pending Flip for locked surface.
- Returns “not handled”; DirectDraw calculates address.
- Exception: app flag bit 0 from settings table (`docs/03`, ContextCreate). With it, Lock returns immediately.

**GetBltStatus (0xB00B3F5E).** In list mode always says “ready” unless Flip for that surface is pending. Does not check chip (certain). In MMIO mode checks 0x2370 bit 8 and 0x2800.

**Flip (0xB00B3A3E) and display start (certain from code).**

- Sets display start in register 0x216C: byte offset, 4-byte aligned, with bits 25 and 26 (`value | 0x06000000`). Writes through MMIO or list packet.
- With D3D context Flip is different: 0x216C gets 0x02000000, address goes to hidden register 0x2F10 (after unlock via 0x2FFC).
- `DDFLIP_NOVSYNC` sets G+0x56 bit 14 and bit 2 of indexed register 0x51.
- Original records pending Flip in device table (old and new surfaces). Considers it complete when 0x2120 bit 2 = 1.
- Before VGA transition, mini-VDD writes 0x04000000 to 0x216C and waits on same bit.
- **Conclusion about 0x2120 bit 2** (probable): bit 2 = no pending display-start change. It is not generic engine readiness, as previous description suggested.
- Starting every list (0xB00BE75E) waits for this bit. Candidate explanation for texture Lock in `D3DBENCH` ending exactly at refresh: Lock starts pending lists and each waits for previous Flip. Check with our own Flip.

**ContextDestroy (0xB00BF5B0)** drains entire ring (close, start pending, wait idle) and zeros current context pointer (certain). **DestroySurface (0xB00B32DE)** closes current buffer and starts it if transfer is stalled (certain).

## One engine owner

2D/3D engine and command list unit are shared by three programs: GDI (`trid9910.drv`), original HAL, and our code. Interleaved register writes from two sources corrupt an operation or hang chip. Rules:

1. **GDI.** When a DirectDraw object exists, `.drv` waits for command list transfer completion and engine idle before every operation (`docs/03`, certain). So our callback only needs to finish programming registers before return. Operation can keep executing, but no partial write remains. We do not start lists outside callbacks, e.g. from timer, unlike original. Measurement 13 Dec 2026 (`W16TEST`, proxy counter, `docs/07`, “G2”): all engine callbacks (DrawPrimitives2, Blt, Flip, Lock, Unlock, ContextCreate, ContextDestroy, GetBltStatus) are called by runtime under Win16Mutex, just as GDI always runs under it. Only CreateSurfaceEx (42 times), which does not touch chip, arrived without it (certain). Win16Mutex is therefore the actual engine lock: GDI and HAL callbacks never write registers simultaneously; anything touching chip outside callbacks (OpenGL ICD) must take it.
2. **Original** owns engine while its D3D context exists (N1 and N2 stages):
   - ContextCreate wrapper waits for our work to go idle before calling original.
   - After last ContextDestroy, original ring is empty (above), so engine returns to us.
   - Count contexts in our ContextCreate and ContextDestroy wrappers, not original variable.
3. **Outside D3D, original works through MMIO, without ring.**
   - Problem: in list mode, original sometimes leaves a closed but not started buffer, e.g. after its Flip or unsupported Blt while previous transfer is active. It starts it only on a later callback of its own. Our MMIO blit would overtake that work. Without reading ring internals, cannot detect it.
   - Solution: G+0x56 bit 18 (`AGPCmdListOff`). Original checks it at entry to every engine callback and when set uses MMIO synchronously (certain from code). `.drv` reads bit only when building `DDHALINFO`, together with `VertexBufEnable` (certain). When bit clears, original rebuilds ring on first callback (0xB00BE56E). Purely programmatic reset of pointers to first buffer, no chip access (certain), so only safe with empty ring.
   - Rule: with no D3D context, bit 18 is set. ContextCreate wrapper clears it before calling original; after last ContextDestroy (ring is empty) set it again. If original set bit itself at `DriverInit` (no AGP), leave it untouched. Before every subsequent `DriverInit`, clear bit (otherwise original skips AGP allocation and reduces ring buffer count, `docs/07`, G4); AGP allocation through IOCTL 0x8002 stays same for whole session.
4. **Before each original callback**, wait for 2D engine idle if our operation may still be running. Original in MMIO mode waits itself, but in list mode before starting a buffer it checks only 0x2800 bit 0, which says nothing about 2D engine (`ENGTEST`). If we issued no work, check costs one variable read.
5. **State bytes in G.** While writing registers set G+0x88 = 0xFF, like original. Otherwise VDD could switch display to DOS midway through writes. Check G+0x56 bits 0 and 10 on entry to each engine callback, like original.
6. **Bounded waits and recovery.**
   - Every wait loop has a time limit (about 100 ms), not a read-count limit.
   - On timeout, reset engine through hidden registers 0x2F40–0x2F50, after unlock via 0x2FFC (sequence in `docs/03`), and log event.
   - Original waits up to 7 s after 5 million reads (`docs/05`).

## Stages

### N0: `new` mode skeleton

- Read `mode=new` and `[new]` from `HAL.INI`.
- Check original version.
- Replacement table alongside `measure` wrappers: slot has pointer to original and optional pointer to our function.
- Access to G and MMIO, bounded wait, reset, events.

Test: `new` with all switches 0 produces same results as `measure`.

Status (12 Dec 2026): done (`hal/newhal.c`), same times as original on Tecra (`docs/05`). Engine reset after timeout not yet: first document constants for 0x2F40–0x2F50 in our own words. Until then timeout logs `TRIDEV_T_TIMEOUT` and forwards call to original.

### N1: 2D through MMIO, without D3D context

**Scope.** Blt (fill, SRCCOPY copy, source/destination key copy), Lock, GetBltStatus, Flip, GetFlipStatus. Everything else goes to original, as do all callbacks when D3D context exists.

**Operation principle.** Asynchronous through MMIO, no command lists:

- Blt writes registers and command, then returns immediately.
- Before submitting next operation, wait for 2D engine idle (0x2800 bit 31). So at most one operation is in flight, but CPU does not wait for completion and returns to app.
- Track surfaces written or read since last observed idle.
- Lock waits only if locked surface is in this set and chip is still working.
- GetBltStatus reports truthfully, not constant “ready.”
- Flip writes 0x216C and records pending state. GetFlipStatus and Lock on surface in pending Flip watch 0x2120 bit 2.
- NOVSYNC: original switches CRTC register 0x51 bit 2 (index 0x3D4, data 0x3D5, through VGA port mirror in MMIO when G+0x62 bit 26, or through ports; certain from code). `ENGTEST` h: with this bit, new display start takes effect in about 94 µs rather than at refresh (certain).

**N1a status (12 Dec 2026):** done and checked on Tecra (`docs/05`): Lock 1.9 µs instead of 17 µs, CPU work between blits overlaps chip work (316 → 157 µs in test 6), no image errors, `D3DBENCH` unchanged and captures byte-identical to original. Call original Unlock without waiting on our operation because it does not touch chip (it only handles motion compensation FourCC surfaces).

**Stage order:** N1a is Blt, Lock, GetBltStatus, checked with `DDTEST`, while Flip remains original. Lock then checks original pending Flip via 0x2120 bit 2, accurate when original is in MMIO mode. N1b is Flip and GetFlipStatus, with full-screen 2D test.

**N1b status (12 Dec 2026):** done and checked on Tecra (`docs/05`, `FLIPTEST`):

- **Flip** writes 0x216C and returns. Window panning carries forward current 0x216C. If previous change is pending, returns `DDERR_WASSTILLDRAWING` (runtime retries). `DDFLIP_NOVSYNC` switches CR51 bit 2 and G+0x56 bit 14, like original, so original sees consistent state after D3D context creation. Forward to original: overlays, FourCC, flags other than `WAIT`/`NOVSYNC`/`DONOTWAIT`, alternate display path (G+0x62 & 0xC), and Flip during full-screen DOS.
- **Before Flip**, wait for our operation on buffer about to appear on screen. Without it, incomplete blit could show on Flip without vsync.
- **GetFlipStatus** checks 0x2120 bit 2. For `DDGFS_CANFLIP`, also reports “still drawing” while 2D engine works, like original.
- **Blt** to buffer being removed from screen waits for change to take effect (without `DDBLT_WAIT`, returns `DDERR_WASSTILLDRAWING`). With original Flip (`flip` group disabled), all chain buffers wait this way. This was missing in N1a: when Flip was original, our Blt drew to buffer still on screen (fixed).
- **Result:** 2D frame without vsync (640×480 fill and 50 32×32 sprites) takes 1709 µs instead of original 2210 µs. Flip itself costs same as original, limited by chip: refresh with vsync, about 90 µs to accept new start without it. `DDTEST` and `D3DBENCH` unchanged; captures identical to original.
- **Remember for N2:** small blit (32×32) takes chip about 8 µs; our code about 1.8 µs. With many small blits CPU waits mostly for chip. List ring frees CPU but does not reduce chip work (probable).

**Color key (12 Dec 2026):** Blt also copies with source and destination key, using original encoding (0x2130 and 0x2134, 0x1000 and 0x10000 bits in 0x2128, value repeated in both halves, only lower bound). Readback confirmed both keys; 2D frame with keyed sprites takes 1665 µs instead of 2096 µs (`docs/05`). N1 scope is complete. Still forward to original: other ROPs, `DDBLT_DEPTHFILL`, stretch, clipping (`IsClipped`), copies from system and AGP memory, formats other than 16 bpp RGB.

**Video memory write queue (12 Dec 2026):** chip has register write queue in video memory (0x2F00–0x2F08, enable 0x2C04 bit 22, `docs/03`). `.drv` uses it for GDI without DirectDraw and disables it when DirectDraw object is created. Our Blt enables it again (`queue` group, `HAL.INI`):

- **Enable:** on first Blt that finds engine idle, with no D3D context, `PCICmdListOff` clear (G+0x56 bit 17), and `.drv` area (DGROUP:0x2D55) nonzero, 16-byte aligned, fits video memory, and is after screen image. Write 0x2F00–0x2F08 like `.drv` and set bit 22.
- **Write without waiting:** while work is in flight and queue enabled, Blt writes registers immediately if estimated total queue cost stays within budget. Cost is pixels (copies × 3) plus fixed 2600 per operation; budget 4 million, about 10 ms chip work. Without budget, queue accepted about 0.5 s of work and wait for completion exceeded 200 ms timeout.
- **Wait:** engine is idle when 0x2120 has neither bits 5 nor 7 and 0x2800 has bit 31. Drain waits first for bit 5, then bit 31. Track up to 8 busy surfaces, then treat all as busy.
- **Disable:** on first ContextCreate, after draining, clear bit 22. D3D state writes whole 0x2C04 anyway, and original assumes queue is off under D3D.
- **Result:** Blt call 1.1–1.2 µs instead of 8–9 µs, 2D frame with 1 ms CPU work 1663 µs instead of 2778 µs without queue and 3327 µs original (`docs/05`).
- **Risks (check on hardware):** when creating DirectDraw object, `.drv` waits for 0x2800 idle pattern and clears queue; if pattern flashes idle during queue work, it may disable it with our writes inside. DIB engine accesses to video memory also wait only on 0x2800. Switching to full-screen DOS while draining queue has same risk as GDI `.drv` without DirectDraw. Disable group with `tecractl.py hal-new --off queue` if problems occur.

**Questions for this stage and `ENGTEST` answers** (12 Dec 2026, details in `docs/05`):

1. *Does 2D engine accept writes while working, and which bit says “done”?* Bit 31 of 0x2800 is 2D engine idle: clears during operation and sets at end; operation programmed after it completes correctly (certain). Bit 0 does not change during 2D operation. Write during operation works through video memory queue (`ENGTEST` q, above); did not test without queue due to hang risk.
2. *Direction on overlap:* chip chooses it itself, no flags (certain for all four directions).
3. *1×1 blits:* unnecessary without D3D context (certain for 600 random operations).
4. *0x2120 bit 2 after 0x216C write:* clears immediately and returns at next refresh (certain).

On Tecra settings (G+0x5E = 0x74E0), command word has bit 16, not bit 17; 16 bpp format code is 1.

**Tests.**

- `DDTEST` with current tests. New ones:
  - `overlap`: alternating blit and CPU work, shows overlap gain;
  - `scroll`: copy within one surface in both directions;
  - `ckey`: color key (done: `DDTEST` 9–11, `FLIPTEST` 8);
  - `flip`: full-screen surface chain (done separately as `FLIPTEST`, N1b).
- Compare `new` mode captures byte-for-byte with original.
- Manual: move windows over test window and switch to full-screen DOS during test (Alt+Enter).

**Expected gain.**

- Blt callback: a few µs instead of blit execution time (currently 162–497 µs for 256×256).
- Lock surface unused by chip: under 1 µs instead of 15 µs.
- Throughput in tight loop unchanged, because chip itself limits it.

Gain appears when program does CPU work between blits, i.e. in 2D games (`overlap` test).

### N2: custom command list ring

**Purpose.** Put many blits and Flip in one list, queue without waiting for idle at every start, and use fences for Lock. For 2D without D3D, deep queue already comes from video memory write queue (N1), so lists are mainly needed under D3D (N3): that is its data path, and original does not use queue under D3D.

**Original ring** (HAL 6.50.6046, from code, to check on Tecra): array of buffer descriptors, 0x18 B each (AGP address, linear start, end of written portion, ready marker, capacity end, next), separate pointers to buffer being written and buffer to start, and current write pointer. Closing buffer pads it with NOPs to 16 B. Starting waits on 0x2120 bit 2 (unless flags say otherwise), writes 0x236C, 0x234C, 0x2350, 0x2354 = 0, and 0x2368 = 0xA0001, and sets G+0x56 bit 20. HAL also writes pointer to its state, linear area start and end, and AGP address to G+0xDD…+0xF1.

**Memory.**

- Original allocates AGP list buffers in `DriverInit` (5 × 3 MB or 4 × 2 MB, `docs/03`).
- When original has no D3D context, its ring is empty, so we can write to same buffers.
- Before handing engine over (ContextCreate), wait for our lists to finish.
- Read buffers' linear and AGP addresses for 0x2350 from original data (certain, `LISTTEST`, `TridHalIcd` block in `docs/07`): Tecra has 4 buffers of 3 MB, start 0xA0001. OpenGL ICD already uses these buffers (protocol `owner`, `hal/tridicd.h`): HAL waits for its lists on entry to every callback.

**Questions to check on hardware** (determine how deep queue can be):

1. Can next list be started when previous transfer ended (0x2370 bit 8 = 0) but engine still working? Original always waits for idle.
2. Does list unit have jump or buffer chain?
3. Is there a register list can write and CPU can read (fence counter)?
4. Does 0x216C write packet stall list until refresh?

### N3: custom Direct3D

**Scope.** ContextCreate and ContextDestroy, `DrawPrimitives2` (state, textures, primitives, Clear), and texture callbacks. Initially leave caps and formats as in original. From this stage original does not touch engine after `DriverInit`, and our ring gets entire list area.

**Stage order.**

1. Transformed (TL) vertices and basic state: `tris`, `itris`, `fill` tests in `D3DBENCH`.
2. Textures: `filltex`, `texlock`, `state`.
3. Remaining states according to shadow register map (`tools/regmap.py`).
4. Windowed operation without draining pipeline on Clear and EndScene (`docs/03`, item 8).
5. Limit queue to 2–3 frames instead of 4 (`docs/03`, item 10).
6. Hardware vertex fetch, redesigned from scratch (item 3).

**First document:** texture and combiner registers 0x2D00–0x2DD8 and vertex format bits (CLAUDE.md, next steps, item 1).

### E1 experiment before N3: windowed operation without drain

Cheap experiment behind switch in `HAL.INI` (`[new] e1=1`, `tecractl.py hal-new --e1`; only switch disabled by default). After original ContextCreate, set window context field +0x284 = 1 as for full-screen. This shows two things:

- benefit of windowed operation without waiting (currently `tris` 8.0 ms windowed, 4.2 ms full-screen);
- whether image remains correct, i.e. whether the drain was needed.

**From original code** (certain): field +0x284 = 1 disables list drain in Clear, EndScene, and before and after screen Blt; BeginScene and `DrawPrimitives2` stop forcing full state resend as long as same context draws. Screen Blt then goes through same list as rendering, so queue preserves order. Original Lock and every GDI operation with DirectDraw object still wait for list completion.

**Result (12 Dec 2026, `docs/05`):** windowed `tris` 6.7 ms instead of 7.9 ms, `vb` 6.7 ms instead of 9.7 ms, `state` 13.2 ms instead of 14.9 ms. Captures match original, on-screen window equals buffer after each test, parallel GDI has no errors. Remaining difference from full-screen (4.1 ms) is 640×480 Blt to screen, about 2.3 ms chip work (probable from copy cost in `DDTEST`).

**Check before enabling permanently:** switch to full-screen DOS and back during windowed D3D. Without forced state resend after return, 3D registers may be wrong if mode change zeros them. Original in full-screen makes same assumption, but app will recreate surfaces after loss anyway.

Eventually (N3), our `DrawPrimitives2` will do same without draining; until then E1 can remain in hybrid.

### 3D diagnosis before N2 and N3 (13 Dec 2026)

Original list capture, packet costs (`LISTTEST`), and `D3DBENCH` variants are in `docs/05` (“3D diagnosis”). Key points for plan:

- **Full-screen original is near chip limits.** Triangles, fill, Z, and textures cost as much as chip work; strips and indices do not reduce time for 10×10 triangles, while a register write in list costs only two-word fetch (46 ns). Original does not wait in `DrawPrimitives2` or Clear, submits only changed register groups, and queues up to 4 frames.
- **Two “losses” from earlier measurements were test errors** (corrected in `docs/03` and `docs/05`): texture change costs 1.7–2.2 µs, not 16 µs, and D3D texture Lock costs 0.2–0.8 ms per frame, not 15 ms. In both cases time came from 256×256 texture reduced to 10×10 px without mipmaps (about 8 µs per triangle).
- **E2 experiment** (D3D texture Lock without waiting for 0x2120 bit 2, using original functions to drain lists) did not change times; code removed.
- **Remaining gains for custom D3D (N3):** CPU in `DrawPrimitives2` (0.19 µs per triangle, about 15% of chip time for these triangles), about 0.5 µs per texture change, Lock waiting only for needed buffers (up to 0.8 ms per frame in apps locking textures), and shorter frame queue (latency, not throughput). For CPU-limited games (software T&L in runtime), a few percent; N3 will not increase chip throughput.
- **Conclusion:** N2 and N3 will not bring a large gain in full-screen D3D. Larger wins are where original waits or has no acceleration at all: windowed D3D (E1), 2D DirectDraw (N1, done), and OpenGL, which works only in software in this package (`docs/03`).

## Criteria to move to next stage

- `DDTEST` and `D3DBENCH` (full-screen, windowed, vsync) pass, and no test is slower than original.
- Captures are identical to original or differences are explained.
- Four-minute test loop without hang: GDISTRES with `DDTEST`, `FLIPTEST`, windowed and full-screen `D3DBENCH`; all correctness tests pass (N1 with queue passes, `docs/05`).
- Switch to DOS and back during test works.
- A hang during work requires only power cycling laptop. Agent automatically returns to `orig` (`docs/05`).

## Risks

| Risk | Action |
| --- | --- |
| Unknown meanings of 0x2800 and 0x2120 bits | resolve N1 questions early with small `DDTEST` experiments |
| GDI and HAL concurrent (Win16Mutex) | resolved: engine callbacks run under Win16Mutex like GDI; outside callbacks (ICD), access chip only under this lock |
| Dependence on original internals in N1 and N2 | version check, fall back to `measure` on mismatch; N3 removes it |
| Original AGP buffers in N2 | use only with original ring empty; wait for our lists before handing engine back |
| Hardware workarounds (1×1 blits, 2D/3D order) | keep until Tecra test shows they are unnecessary |

## Vsync disabled permanently (`[new] novsync`, 19 Dec 2026)

User does not want vsync. Previously, vsync in full-screen depended on app flag `DDFLIP_NOVSYNC` on every Flip; original and our Flip honor it (CR51 bit 2), no driver-forced setting. `[new] novsync=1` option (requires `flip=1`, default 0) adds `DDFLIP_NOVSYNC` to every Flip at entry to our callback, including when original handles Flip with D3D context. Enabled on Tecra. `FLIPTEST` (tests 1–3): Flip requested with vsync by app takes 21 µs instead of about 16.4 ms; 2D frame with vsync 1.5 ms instead of 16.4 ms (certain). Cost: tearing; games paced by frames may run too fast.

**3DMark 2000 Pro** (build 340, `C:\Program Files\MadOnion.com\3DMark2000`), default suite: 1024×768, 16-bit color and textures, triple buffering, 16-bit Z, CPU vertices (Pentium III optimizations), `new` mode before `novsync`: **1668 points** (`work/results/3dm/new1.txt`, result dialogs captured using `LOGWAIT -win successfully -dump … -close`). CALL events (`tools/tecra/flipflags.py`) showed 3DMark itself calls Flip with `DDFLIP_NOVSYNC` (1612 of 1615 Flips in about 100 s), so vsync did not limit score. Free version lacks `/batchrun`; Pro has it (wizard-generated `.brs` file), not used yet.
