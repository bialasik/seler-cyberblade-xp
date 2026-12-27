# Direct3D on CyberBlade XP: analysis and acceleration plan

19.12.2026 · Tecra 8200, 1023:9910 rev. 63h, Win98 SE, HAL 6046 in `new` mode
(Direct3D entirely in Trident's original driver; our intermediary only measures and handles 2D).

**Conclusion.** In fullscreen at 1024×768, Direct3D waits for the chip: in 3DMark 2000, the application
stalls in `Flip` (waiting for room in the frame queue) for 53–74% of each test. This does not mean
the chip is operating at its limit. Some of its work depends on how the driver configures and feeds it:
where buffers are located, the triangle format, where the chip fetches lists, and how it performs Clear.
Register reads (section 2) showed that the chip in the Tecra is clocked below catalog specifications,
while its raw capabilities are close to TNT2 M64. Yet in 3DMark it trails M64 by 15–20%, while our
OpenGL ICD reached M64 performance (docs/28). That gap is room the driver may recover. The biggest
unknowns are slow triangle setup in the chip and unused memory bandwidth during Z testing. Both must
first be measured using custom lists (stage D0), since they may result from configuration rather than silicon.

## 1. What we know (measurements)

| Fact | Value | Confidence, source |
| --- | --- | --- |
| 3DMark 2000, 1024×768×16, Z16, triple buffering | 1668 points (TNT2 M64 on similar P III: about 1900–2000) | certain / estimate, docs/06 |
| Time in `Flip` (waiting for chip) in 3DMark tests | 53–74% of time, 38.0 s of 81.6 s total | certain, `udp-20261219-195423.bin` |
| CPU time in `DrawPrimitives2` | 4–12% of time, avg. 23 µs, 374 B of commands, 143 vertices | certain, same capture |
| Fullscreen frame queue | up to 4 frames, DP2 and Clear do not wait | certain, docs/05 |
| 16 bpp fill (GLBENCH p): color only / Z / one texture / two textures with Z | 260 / 123 / 151 / 69 Mpix/s | certain, docs/09 |
| 16 bpp fill in D3D (D3DBENCH): no Z or texture / with texture / with Z | 221 / 123 / 97 Mpix/s | certain, docs/05 |
| Empty D3DBENCH frame with Clear and Flip at 640×480 | 1.84 ms | certain, Clear alone measured in D0.4 |
| Untextured triangle: 2×2 px / 10×10 px | 0.46–0.68 µs / 1.18 µs | certain, docs/05 D2 |
| 10×10 triangle in strips (6 words instead of 16) | 1.18 µs, unchanged | certain, docs/05 D2 |
| Fetching command list from AGP | 23 ns per word (174 MB/s), list overhead 7 µs | certain, LISTTEST |
| List triangle without shared vertices | 16 words (3 × 5 + command); 6 with reuse | certain, capdec `cap-d3d.bin` |
| AGP | 4× with SBA, queue of 32 requests (bridge maximum), no fast writes | certain, `AGPINFO.EXE` |
| Texture change | 1.7–2.2 µs | certain, docs/05 |
| Vertices | always in system memory, copied by CPU to list (path B) | certain, docs/05 |

## 2. Chip configuration in the Tecra (register read, 19.12.2026)

`VGAREGS.EXE` (read-only, `work/results/d3d/vgaregs.txt`) and `.drv`/mini-VDD code.

| Item | Readout | Meaning | Confidence |
| --- | --- | --- | --- |
| GR B8 memory straps | 0x74 | bit 4 = 1: internal 64-bit bus; bit 3 = 0: no second memory port | certain per `.drv` code; bit meanings probable |
| 0x2126 | 0x01 | bit 1 (128-bit bus) clear | certain |
| Memory clock SR16/SR17 | 0xD7 / 0x84 | (215 + 8) × 14.318 / ((4 + 2) × 2²) ≈ 133 MHz | probable: same formula on SR18/SR19 gives 65.0 MHz, pixel clock for 1024×768@60 |
| CR28 bits 0–2 | 3 | 120 MHz in X.org, but only for SGRAM chips | needs checking for 9910 |
| Engine clock | 133 MHz | equal to the memory clock: the rasterizer alone does 1.99 pixels per clock ([40](40-pipelines-and-memory-bus.md)) | certain |

**The driver does not throttle the chip here.** `.drv` sets bus width and second port based on GR B8 straps
(register switches `InternalBusIs128` and `EnableDualPort` from docs/03 are effectively overwritten at startup);
mini-VDD does the same based on CR5D. `ZDualPort` and `TDualPort` in the HAL apply to surfaces above 16 MB
from the start of card memory, which the Tecra does not have (probable). `EnableAGPAdjust` is absent from
the Tecra register. We do not change clocks (CLAUDE.md).

**Catalog specifications versus Tecra.** 332 Mpix/s, 1328 Mtex/s, and a 128-bit bus describe a desktop
Blade XP at 166 MHz. The Tecra has 64-bit and about 133 MHz: peak 266 Mpix/s and 1.06 GB/s.

| | CyberBlade XP in Tecra | TNT2 M64 |
| --- | --- | --- |
| Pipelines × clock | 2 × about 133 MHz (probable) | 2 × 125 MHz |
| Peak fill | about 266 Mpix/s | 250 Mpix/s |
| Memory | 64 bit × about 133 MHz SDR = 1.06 GB/s | 64 bit × 143–150 MHz = 1.14–1.2 GB/s |

On paper the chips are close, with M64 having a slight memory advantage (7–12%). The earlier statement
that TNT2's 3DMark advantage “comes from the chip” was too strong: the numbers indicate at most a few
percent difference in memory. The rest may be explained by the driver.

**Where the chip is and is not utilized** (bandwidth at 1.06 GB/s, 16 bpp):

| Work | Measurement | Utilization | Conclusion |
| --- | --- | --- | --- |
| Color only | 260 Mpix/s, 520 MB/s | about 98% of 2 pixels per clock | pipelines run at full rate |
| Z test and write | 123 Mpix/s × 6 B = 738 MB/s | about 69% bandwidth | possible losses from SDRAM row changes (color and Z in same bank); driver selects buffer placement |
| Z rejection | 413 Mpix/s × 2 B = 826 MB/s | about 78% bandwidth | same |
| Color and Z Clear | 1.23 MB in 1.421 ms = 865 MB/s | about 81% bandwidth | ZPLACE, 2D through list, D0.4 |
| Triangle setup | 0.46–0.68 µs, or 60–90 clocks | unknown | very slow; TNT2 setup is several times faster. Unknown how much depends on vertex format and switches set by original driver |
| List fetch | 174 MB/s from AGP 4× (about 16% of bus) | AGP queue at maximum | command reader limit; lists in card memory not tested |

### 128-bit bus and AGP: what can be changed

**128-bit bus: tested on Tecra (19–20.12.2026), no gain, closed.** (Correction 22 Dec 2026, [40](40-pipelines-and-memory-bus.md): the VBIOS writes these bits from byte 74h in its ROM; they are not read from the board.) GR B8 bit 4 and CR5D bit 0 are straps
read at startup. The driver takes `InternalBusIs128` and `EnableDualPort` bits from them (G+0x5E bits 2 and 3),
overwriting the Windows registry entry, and writes 0x2126 = 0x01 (bit 1 = 128-bit). Trials (`BUS128.EXE`,
`AGP128.EXE`, results in `work/results/d3d/`):

| Trial | Result | Confidence |
| --- | --- | --- |
| Set `tConfig\InternalBusIs128`="1" and restart | no effect: after startup 0x2126 = 0x01 (strap wins) | certain |
| 0x2126 bit 1 with driver running: patterns in card memory, 2D copy | 0 errors, also for data written before switch; fill 876 MB/s and copy 541 MB/s as in 64-bit | certain |
| Same without AGP reset (CR3A bit 2), then 3D | 3D engine stops drawing lists (black frames, immediate end); Windows restart does not help, power off does | certain |
| Change 0x2126 under lock with idle engine, and two CR3A bit 2 pulses (“AGP Software Reset” in i1; also done by `.drv` at startup and mini-VDD after resume) | lists work, fetch 23 ns per word as in 64-bit, register write from list works, 3D works after return | certain |
| D3DBENCH windowed in 128-bit mode | times as in 64-bit (within noise) | certain |
| D3DBENCH fullscreen while another program holds the bit | hang (bit reset during mode change, without AGP reset) | certain |
| Driver memory flag (G+0x5E bit 2) set once with `BUS128 gflag` | `.drv` recalculates it from strap on fullscreen transition (G+0x5E e4 → e0, 0x2126 → 01); benchmark runs in 64-bit | certain |
| HAL `[new] bus128=1` (diagnostic): flag, 0x2126 bit 1, and AGP reset after each `DriverInit` and at `Flip` if flag clears, only with idle chip | mode held throughout fullscreen D3DBENCH (from 1.6 s to 16.1 s of 17 s), image rendered; all 19 tests as in 64-bit (clear 1840 µs, fill 11 162 µs, filltex 20 049 µs, tris 4287 µs), 3D works after return | certain |

Dword 0x2124 is the 2D engine command word: byte 0x2124 is the command (`.drv` writes only that byte),
while bits 16 and 17 (byte 0x2126) are taken by both HALs from G+0x5E for each Blt command. Bit 17 is thus
128-bit mode. Our HAL now reads these bits for every command, like the original (previously once at startup).
`.drv` recalculates the flag from the strap on every mode change, including after `DriverInit`.

Result: holding the mode in fullscreen changes no timing, including fill-limited tests (fill, filltex, big).
The bit most likely switches an internal chip path, not the external bus, since card-memory data remains correct
(probable). `bus128` remains in the HAL as a diagnostic, disabled by default. Driver conclusion: each change
to 0x2126 requires an AGP reset (CR3A bit 2).

**AGP on the bridge and protocol side: everything is at its maximum.** 4× (the highest AGP 2.0 and 815EM mode), SBA enabled, queue of 32 requests. Fast Writes: status bit 4 is clear both on the 815EM and the card, so neither side supports them. `EnableAGPAdjust` (GR A1/GR A2) appears to tune the electrical interface (delays, impedance); we leave it alone, as with timings.

**AGP and arbitration on the chip side: unused fields.** Block 0x2300–0x2370 in XP matches the CyberBlade i1 datasheet (VIA VT8601A, “Graphics Accelerator AGP Registers,” pp. 61–64), confirming use of 0x234C, 0x2350, 0x2368, and 0x2370 in the HAL. Tecra readout (`work/results/tl/MMIO1.BIN`) and field meanings per i1:

| Register | Tecra | Field per i1 | Potential effect | Confidence for XP |
| --- | --- | --- | --- | --- |
| 0x236C bit 22 | 0 | Long Read Command Enable: long AGP read requests (up to 4 × length) | faster list fetch (174 MB/s, 16% of bus) | tested: no change (below) |
| 0x236C bit 23 | 0 | High Priority Command Enable | high-priority list requests on bridge | tested: no change |
| 0x236C bits 19–21, 16–17 | 0 | priorities of channels 0–2 on system and card-memory sides | channel order (list, AGP textures, copies) | tested (20, 16–17): no change |
| 0x2364 | 0 | channel arbitration counter thresholds | same | to test |
| 0x2340/0x2344 | arbitrary values | i1: command list in card memory (start, size) | list without AGP, different latency | doubtful: in XP list queue moved from 0x23B0 to 0x2F00, and read appears to be unused register |
| SR0D bits 7–4 | 6 | display queue request threshold (empty by 24 levels) | fewer engine interruptions for screen refresh | probable (extended VGA may differ) |
| CR1A–CR1C | 00 / 75 / 9D | arbiter “kill” counters: requests to accept before changing owner | longer engine bursts, fewer SDRAM row changes | doubtful for XP |
| CR62 bits 1–2 | 0 / 0 | arbitration policy: fixed priority or round-robin | same | doubtful for XP |

**AGP field measurement (20.12.2026, `AGPCTL.EXE`, `work/results/d3d/agpctl-2.txt`): no gain.** Wrote 0x236C via MMIO with bit 22, bit 23, both, bit 20, bits 16–17, and all bits 16–23, with original ring empty; restored 0x10000000 after each variant. In every variant, readback of 0x236C remains 0x10000000, register write from list works, and 256 K NOPs take 6113–6115 µs, i.e. 23.3 ns per word (171 MB/s), same as without changes. Fields either do not exist in XP, or are write-only and do nothing (block is partly write-only: HAL writes 0xA0001 to 0x2368, read returns 0x20001). Certain: these bits do not speed list fetch. 23.3 ns is about 3.1 clocks at 133 MHz per word; unchanged time regardless of AGP settings suggests the command reader, not AGP, is the limit (probable; D0.3 with a list in card memory will resolve it). We did not touch 0x2364: i1 describes only channel 2, which lists do not use.

**Memory arbitration (20.12.2026, `ARBTEST.EXE`, `work/results/d3d/arbtest-1.txt`): do not touch.** Per i1, CR1A, CR1B, CR1C are “kill” counters for display, high-priority, and low-priority queues (requests to accept before handing over memory, 00 = unlimited); CR62 bits 1 and 2 are the policy (fixed or round-robin). Tecra values: 00, 75, 9D, 40. Measured with 2D engine (100 fills and 100 copies of 1024×512), restoring after each variant:

| Variant | Fill | Copy | Notes |
| --- | ---: | ---: | --- |
| original | 876 MB/s | 541 MB/s | |
| CR1C = 00 | 1498 MB/s | 584 MB/s | above 64-bit bus physical limit at 133 MHz (1064 MB/s); card-memory image corrupted after run |
| CR1B = 00, CR1C = 00 | 1396 MB/s | 590 MB/s | same |
| CR1C = 20 | 1026 MB/s | 517 MB/s | slower copy |
| CR1B = 00 | 884 MB/s | 546 MB/s | +1% |
| CR62 bit 1 (high-priority round-robin) | 884 MB/s | 545 MB/s | +1% |
| CR62 bit 2, CR1A = 40 | unchanged | unchanged | |

A fill rate above the physical bus limit means the engine did not write everything or reported completion too early; after the run the desktop image was corrupted (colored noise, screen refresh helped). A second run checking contents corrupted the image so badly that the Tecra had to be reset, and the result file was empty. CR1C = 00 corrupts card-memory data (certain: image corrupted twice, only with this setting). Other variants yield at most 1%. Closed: do not change arbitration registers. Note: SR50–SRBF and CR66–CRD7 blocks differ between Windows starts even without tests (`vgaregs-128boot.txt` versus `vgaregs.txt`), so changes after a test do not indicate damage.

**VBIOS: CR1B–CR1D are most likely memory timings, not arbitration (20.12.2026, `VIDEO.ROM` from C000 after startup, `work/results/rom37/`).** VBIOS 1.60 sets CR1B, CR1C, and CR1D in the same startup routine that programs the memory clock (PLL in SR16/SR17). Both values come from tables indexed by the same frequency number; for the Tecra the number is fixed (3). Frequency calculated from PLL (14.318 MHz × (N+8) / ((M+2) · 2^K), N = SR16, M = SR17 bits 0–5, K = SR17 bits 6–7):

| MCLK | SR16 SR17 | CR1B CR1C CR1D |
| ---: | --- | --- |
| 100 MHz | 30 80 | 65 9C 63 |
| 125 MHz | 3E 42 | 65 9C 63 |
| **133 MHz (Tecra)** | **D7 84** | **75 9D 63** |
| 143 MHz | 3E 05 | 75 9D 63 |
| 150 MHz | 22 40 | 75 9D 63 |
| 165 MHz | 26 40 | 85 A6 64 |
| 188 MHz | 54 05 | A5 A7 64 |
| 202 MHz | 5B 05 | A5 A7 64 |

Values read on Tecra (CR1B 75, CR1C 9D, CR1D 63, SR16/SR17 D7/84) match the 133 MHz row (certain). The three bytes rise together with memory clock and do not depend on display mode, while VBIOS clears CR1A separately. This behavior fits SDRAM controller timing parameters (clock counts), not arbiter counters. The i1 description (“kill” counters) most likely does not apply to XP (probable). This explains CR1C = 00: apparent fill above bus limit and corrupted data look like timings that are too short. Changing CR1B–CR1D changes SDRAM timings, which we do not do under the project rule from 13.12.2026. The first ARBTEST run changed them unknowingly; there will be no further trials.

**PCI headers of card and bridges (20.12.2026, `PCIHDR.EXE`, read-only, `work/results/d3d/pcihdr.txt`).**

| Device | Register | Value | Meaning |
| --- | --- | --- | --- |
| card 01:00.0 | command / status | 0007 / 0230 | I/O, memory, and bus master enabled; 66 MHz, capability list |
| card | latency timer (0x0D) | **0x08** | 8 clocks; applies only to PCI transactions (FRAME#) when bridge takes GNT# |
| card | cache line size (0x0C) | **0x00** | unset: card as PCI master can use only ordinary Memory Read, not Memory Read Line/Multiple |
| card | AGP status / command | 20000207 / 1F000304 | 1/2/4×, SBA; 4×, SBA, 32 requests enabled |
| AGP bridge 00:01.0 | latency primary / secondary | 0x40 / 0x40 | |
| AGP bridge | memory window, control | F7F00000–FDFFFFFF, 0x08 | VGA enabled |
| host 00:00.0 (82815) | AGP status / command (capability 0xA0) | 1F000207 / 00000304 | 4×, SBA |
| host | APBASE (0x10), size (0xB4) | F0000000, 0x30 | 64 MB aperture (APSIZE bit 3 = 0, certain per 82815EM datasheet) |

If the chip fetches lists with pipelined AGP requests (SBA), latency timer and cache line size do not matter. If it fetches them with ordinary PCI reads over the AGP bus, cache line size 0 limits it to Memory Read, and 82815 may then return short bursts with full memory latency for each; 171 MB/s (below even AGP 1× peak, 266 MB/s) fits that picture.

Measurement (20.12.2026, `PCIW.EXE` + `AGPCTL.EXE`, `work/results/d3d/PCIA0..2.txt`, `pciw.txt`): writing cache line size 8 to the card does not stick (readback 0), so the card lacks this register and does not use Memory Read Line/Multiple (certain). Latency timer 0x40 is accepted, and list fetch is unchanged: 23.3 ns per word before, during, and after (171 MB/s). After the test the card is back to 0x08 (dump `pcihdr2.txt` matches initial). PCI-side bus settings therefore do not limit lists; the most likely remaining limit is the chip command reader (about 3 clocks per word).

**82815EM chipset and CPU side (20.12.2026, Intel 82815EM GMCH2-M datasheet, `WCTEST.EXE`, `AGPCTL.EXE p`).** Everything concerning card/system communication is set correctly or has no performance impact:

| Register / measurement | Tecra | Assessment |
| --- | --- | --- |
| AGP Fast Writes | absent | 82815EM does not support them (datasheet: “does not support the use of AGP Fast Writes”); card bit is clear too; CPU writes to card go as PCI (certain) |
| GMCHCFG 0x50, APCONT 0x51 | 0x40, 0x06 | fixed arbiter priority (recommended), aperture enabled and locked after configuration |
| AGPCTRL 0xB0 | 0x80 | aperture address translation buffer (GTLB) enabled (normal operation) |
| AMTT 0xBC, LPTT 0xBD | 0x00, 0x00 | Intel defaults: minimum bus ownership time disabled for PCI master and low-priority AGP requests |
| ATTBASE 0xB8 | 0x00000000 | odd with working lists from aperture (F2000000+); unexplained, no effect on operation |
| CPU write to card memory | 116 MB/s for 4, 8, 16 B writes and `movntps` | write-combining works (certain: one million writes to same address = 422 million/s, as in RAM); 32 B packet takes about 275 ns, about 18 AGP clocks instead of 10–11 for full burst; limit is card or CPU→AGP write path in 82815 (no settings) |
| CR39 (card bus interface) | 0x05 | original `.drv` clears bit 1 (CR39 = CR39 & ~2 \| 5), Linux tridentfb sets \|= 6; trial 0x07 (`WCTEST b`): bit 1 is read burst (MMX read 6 → 9 MB/s), write unchanged, no data errors (certain); bit 2 (write burst) already enabled |
| MISCC 0x72 | 0x0000 | no memory bandwidth limiting (power throttle disabled) |
| Card PCI retry (CR55 bits 6–7, CR62 bit 6) | enabled (CR55 0x9F, CR62 0x40) | **disabled trial (`WCTEST r`, 20.12.2026): CPU write to card memory 116 → 191–198 MB/s (+65%), no data errors, read unchanged (certain).** Original `.drv` does the same with `PCIRetryOff` = “1” in `tConfig` (G+0x62 bit 19, default 0; on mode setup CR55 &= 0x3F, on return from DOS CR62 &= 0xBF) |
| CPU write to AGP list memory | 588 MB/s (docs/09) | write-combining works |
| AGP bridge prefetchable window (PMBASE/PMLIMIT 0x24) | disabled (FFF0 / 0000); card BAR0 FC000000 reported non-prefetchable | trial (`WCTEST w`, 20.12.2026, with PCI retry disabled): framebuffer FC000000–FDFFFFFF in prefetchable window, rest F7F00000–FBFFFFFF ordinary; write 190–198 MB/s and read 5–6 MB/s as before, no data errors (certain). 82815 does not combine 32 B packets in this window into longer bursts; about 195 MB/s is the limit for 32 B packets at 266 MB/s PCI write rate over AGP |
| CPU read from card memory | 5 MB/s with 4 B words, 6 MB/s MMX 8 B | about 800 ns per read; driver and ICD avoid it anyway |
| polling list status every 0, 1, 5, 20, 100 µs | 23.3 ns per word each time | CPU MMIO reads do not take bus from card (certain); AMTT and LPTT cannot improve this |

**`PCIRetryOff` = “1” on Tecra (20.12.2026, `work/results/pciretry/`).** After setting and restarting,
`.drv` itself sets CR55 = 0x1F and CR62 = 0x00 (verified with VGAREGS). Before → after:

| Test | Retry enabled | Retry disabled |
| --- | --- | --- |
| WCTEST, CPU write to card memory | 116 MB/s | 191–197 MB/s, no data errors |
| D3DBENCH (19 scenes, fullscreen) | | unchanged within 1–2% (`texlock` 8706 → 8626 µs, `texfree` 8658 → 8498 µs) |
| DDTEST | | unchanged (fill 150 → 160 µs, one run) |
| Quake 3 `demo001` 640×480, fullscreen / window | 51.1 / 48.4 fps | 51.1 / 48.5 fps |
| Quake 2 `q2demo1` 640×480 windowed | 51.3–51.4 fps (earlier runs) | 51.1–51.3 fps |
| GDISTRES 127 s with D3DBENCH ×9 | | no hang, 0 bad pixels (432 checked, rest occluded) |
| GDISTRES with Quake 3 windowed | | no hang, 0 bad pixels out of 100 224; Quake 3 45.3 fps under GDI load |

Conclusion: games and chip-limited tests do not gain because the CPU barely writes to card memory while drawing. The gain applies to GDI (`.drv` draws in software directly to card memory), texture uploads, video, and software rendering in the ICD. Stability tests (about 3 minutes under list and GDI load) had no hangs; longer use remains to be checked. Disable with `regedit /s C:\TRIDTEST\PCIRON.REG` and restart.

The only settings that might still change something are AMTT and LPTT under heavy simultaneous CPU-to-card traffic and list fetch. But the list needs 171 MB/s of the 1066 MB/s AGP 4× bus, and CPU writes to the card are at most about 195 MB/s, so there is ample headroom; I am not testing them. I do not touch RAM registers (DRAMT, PAM, BUFF_SC = buffer strength).

AGP fields are pure protocol and request-order settings, not clocks or timings. The worst effect of a bad setting is a chip hang, cleared by restart. Memory arbitration fields can cause flicker or screen garbage if set incorrectly (display queue cannot keep up); this also clears after restart but calls for greater care.

## 3. Improvements ranked by priority

Priority means likelihood of a noticeable FPS increase in fullscreen D3D games. Start with points where the driver may limit the chip; each begins with a measurement using custom lists (without Trident code), which may close the issue.

### D0. Measurements (prerequisite for the rest, 2–3 days)

0. **Chip AGP fields: done, no gain** (section 2, `AGPCTL.EXE`). Original description: same NOP and register-write list, measured in ns per word, with 0x236C bit 22 (long reads), then bit 23 (high priority), then 0x2364 thresholds. Restore 0x10000000 and 0 after each run. If fetching speeds up, our HAL sets the same bit before original lists (D2) and ICD start.
1. **Z placement relative to color, completed 20.12.2026.** [ZPLACE](34-zplace.md) at fixed pitch and gaps from 0 to 4 MiB showed no repeatable gain above 5% for writing, rejection, two textures, or blending. D1 is deferred.
2. **Triangle setup cost: done** (20.12.2026, `TRICOST.EXE`, `work/results/d3d/tricost-2..5.txt`, four runs agreeing within a few ns). Custom lists, 64×64 target, 2×2 px triangles, time per triangle = (t(4000) − t(1000)) / 3000:

   | Variant | Words per triangle | ns per triangle | Word fetch alone |
   | --- | ---: | ---: | ---: |
   | x y z rhw color, three new vertices (as original for untextured triangles) | 16 | 372 | 372 |
   | same + specular color | 19 | 442 | 442 |
   | same + u0 v0 (as one texture) | 22 | 512 | 512 |
   | x y z color, three new | 13 | 345–349 | 302 |
   | fan, one new vertex (5–6 words) | 5–6 | 345 | 116–139 |
   | fan rejected by chip culling | 5 | 119 | 116 |
   | 16 words, rejected by culling / 0 px / 8 px / flat | 16 | 372 | 372 |
   | 16 words with Z test and write | 16 | 392–399 | 372 |

   Conclusions (certain for these lists):
   - **A drawn triangle costs at least about 345 ns** (about 46 clocks at 133 MHz, at most about 2.9 million triangles per second), regardless of format, shading, or size up to 8 px.
   - **Above about 15 words, list fetch dominates:** 23.3 ns per word. Original format without texture (16 words) is only 8% above the floor; with one texture (22 words) it is 48% above; with two textures (28 words, 652 ns) it is nearly twice the floor.
   - **A triangle rejected by chip culling costs only fetching its words** (119 ns at 5 words, 372 ns at 16): chip skips setup but still fetches words. CPU culling saves the entire fetch.
   - A 0 px triangle costs the same as a 2 px one: no early rejection of empty triangles.
   - Format without rhw and color (only x, y, z) stalls the list reader (hang until restart).
   - In D3DBENCH, a small triangle in the original cost 0.46–0.68 µs, while here with Z it costs 0.39–0.40 µs; the difference comes from the original path (to be checked in its list capture).

   Implication for D2: for textured triangles sent as three new vertices, shorter output (vertices shared via slots, CPU culling instead of chip culling) reduces chip time per drawn triangle by about 1/3 and eliminates it for rejected triangles. FPS gain depends on how much frame time the game spends setting up triangles rather than filling.
3. **List in card memory: done, unavailable in XP** (20.12.2026, `LISTFB.EXE`, `work/results/d3d/listfb-*.txt`). Channel 0 from i1 (“FB Command List,” 0x2340 start, 0x2344 size, 0x2368 bit 0 enable, 0x2370 bit 0 busy) either does not exist or works differently: 0x2340 and 0x2344 accept all 32 bits (in i1 bits 31–19 are “always 0,” so this is probably ordinary memory), and a list in a card-memory surface (write 0x2130 and NOPs, start in bytes or 8 B words) does not execute after either writing size or enabling channel 0; busy bit does not set. AGP list works normally afterward (certain). No Trident driver uses these registers. The original's second list-start mode (0x2368 = 0xA0000) gives the same 23.3 ns per word (`agpctl-3.txt`). We cannot resolve “reader or AGP,” but practical conclusion is the same either way: no path bypasses AGP, so list words per triangle matter (D2).
4. **Clear, completed 20.12.2026.** [ZPLACE](34-zplace.md) confirms 2D at 16 bpp is faster than a 3D quad. Packing pairs of pixels into 32 bits does nothing. In D3DBENCH capture the original already uses 2D.
5. **Original list capture in 3DMark 2000: done** (20.12.2026, `[hal] capture=100`, `MARKTICK.EXE 10` = marker every 10 s, 41 markers, score 1667 during capture, `work/results/d3d/cap3dm.bin`, `python3 -I tools/tecra/tristat.py`). First 100 KB of lists saved from each 10 s window (58 300 triangles); entire run was 758 MB of lists over 406 s.

   | Tests (markers) | Words per triangle | Three new / one new vertex | List rate at window start |
   | --- | ---: | --- | ---: |
   | games, Helicopter and Adventure (2–25, 40–41) | 16–25 (12 in 9) | mostly three new | 0.45–0.75 million words/s |
   | fill and textures (28–32, 36–39) | 8–11 | almost all strips | 0.01–0.05 million words/s |
   | screens between tests (26–27, 33–35) | 15–16 | half and half, 20–67% of words are state | – |

   Formats: 7 words per vertex in most tests, 8–10 in some game tests, 5 in one. Command with chip culling bit in 0–36% of triangles (70% in one window); second texture in 0–99% depending on test.

   Conclusion (probable from list rate): in game tests the chip receives about 0.5–0.75 million words per second, or 30–45 thousand triangles per second. Per D0.2 model that is about 1.5% of chip time fetching lists and about 2% setting up triangles. Total capture produces 1.9 MB/s of lists, about 1% of chip time. D0.2 model estimates 25.7 ms for captured triangles versus 20.1 ms at the 345 ns floor alone, so even reducing triangles to the floor saves only about 22% of that 2–3%. **In 3DMark 2000, triangle setup and fetch do not limit the score**: chip time goes to fill work (Z, textures, blending, Clear), or the chip waits for the CPU (which computes vertices). Earlier D2 estimate (6–10 ms per frame) was an order of magnitude too high. Separating CPU and fill remains (below).

   **Correction (27 December 2026):** this is too low for Helicopter High. The recording covered only the start of each 10 s window. In a complete replayed frame, list fetch and triangle setup take about 14% of chip time ([48](48-helicopter-plan.md), section 2).

   Original plan for this item: **break down 3DMark.** Batch mode (`/batchrun`) or details window via `LOGWAIT -dump`: separate test results, two runs; `[hal] capture` (ring) during tests: words per triangle, vertex formats, Clear, states. Also diagnostic switches in intermediary (no Z, no textures, no blending, 1×1 viewport) to separate fill, Z, textures, and geometry time.

### D1. Buffer placement (deferred after D0.1)

At 1024×768, an extra 4 MiB yielded median gain of 3.4% for Z writes, 1.4% with two textures, and 1.7% while blending. VRAM cost and spread do not justify changing allocator.

### D2. Shorter and cheaper triangle (P3 after D0.5: irrelevant to 3DMark 2000)

- Custom triangle emission for closed batches of D3DTLVERTEX (part of N3 from docs/06): shortest vertex format for state, no unnecessary switches from D0.2, reuse vertices in strips and indexed lists (16 → 6–7 words), skip repeated command (docs/30). Emission code exists in ICD (`gl/hwtri.c`). Leave remaining DP2 in original.
- If D0.3 shows faster fetch from VRAM: list buffers in card memory for scenes with many triangles.
- Gain: per D0.5 at most about 0.5% of chip time in 3DMark 2000 (triangles are 2–3% of chip time, reducing them to the 345 ns floor saves about 22% of that). Worthwhile only in games with many more triangles per second; otherwise D2 drops to P3. Medium risk (original context state).

### D3. Alpha test during transparent blending (P1, no image change)

- For SRCALPHA/INVSRCALPHA or SRCALPHA/ONE blending without alpha test, add alpha > 0 test: a fragment with alpha 0 changes nothing, and the chip then neither reads nor writes the target. In ICD (`alphazero`) this gave Quake 3 +1.6% and fewer long frames.
- Implement in intermediary: add states to DP2 or patch context shadow registers.

### D4. Clear (closed for RGB565 and Z16 after D0.4)

Keep 2D fill. Earlier 4.7 ms forecast came from scaling the time of the whole empty frame. Clear alone at 1024×768 took 3.627 ms.

### D5. Image-changing options (P2, disabled by default, “3D Driver” tab)

| Option | Mechanism | Expected effect |
| --- | --- | --- |
| 16-bit textures | do not report 8888 formats (`TextureFormatCnt`) | half texture bandwidth in games using 32-bit |
| Bilinear instead of trilinear filtering | `MIPFILTER_LINEAR` → `POINT` | faster sampling |
| LOD shift +0.5 | add to LODBIAS | less texture bandwidth, slightly blurred image |
| 16-bit Z | do not report Z24/32 | half Z bandwidth |
| DXT texture compression on upload | convert RGB565/4444 to DXT1/3 (chip supports DXT, docs/08) | 4–8× less texture bandwidth, quality loss |

### D6. Windowed D3D without pipeline flush (P2, window only)

- E1 (`[new] e1=1`): `vb` test in window 9.7 → 6.7 ms. Missing tests: switch to DOS, mode change, and multiple contexts (docs/06). 30–45% gain windowed, zero fullscreen.

### D7. Textures in AGP (P3)

- Original reports 15 MB local and 20 MB in AGP (`AGPTexSys=1`). DirectDraw places textures
  in card memory first; they go to AGP when it fills or at application request
  (`DDSCAPS_NONLOCALVIDMEM`).
- **Measurement 20.12.2026** (`D3DBENCH a`, fullscreen 640×480, `PCIRetryOff` = “1”, logs in
  `work/results/agptex/`; new scene 20 `upload`: like `texfree`, but CPU writes the entire
  256×256 texture 8 times, i.e. 1 MB per frame):

| Test | Card memory | AGP |
| --- | ---: | ---: |
| 20 upload, 1 MB CPU write to texture per frame | 16.6 ms | 23.9–24.1 ms |
| 12 tex1, minification without mipmaps | 10.0 ms | 8.4 ms (10.0 ms in one of two runs) |
| 3 filltex, 8 screens, magnification | 20.0 ms | 20.8 ms (13.12: 20.0 ms) |
| 19 mip | 3.34 ms | 3.34 ms |
| 18 nolock, textured rectangle and 2000 triangles | 8.3 ms | 6.7 ms |

  Sampling from AGP is not slower and can be faster when minifying without mipmaps. CPU texture upload is slower.
- **AGP texture heap is unbuffered** (certain, WCTEST mode `a`). DirectDraw has AGP heap
  F0C00000–F1FFFFFF (linear D121E000–D261DFFF, flags 0x19 with ISWC, 20 MB committed). Across all
  160 textures of 256×256, 4 B word writes run at 65 MB/s (8–16 B: 132 MB/s), and writes to the
  same address at 16 million per second; with combining, this would be several hundred million.
  HAL list buffers in the same aperture (F2000000–F2BFFFFF) have write combining: 588 MB/s (docs/09).
  For comparison, writes to card memory are about 195 MB/s.
- **Cause: MTRR (certain, read 20.12.2026).** Read through custom VxD `TRIDMSR.VXD`
  (read-only, program `MTRRRD.EXE`, result in `work/results/agptex/mtrrrd.txt`):

| MTRR | Range | Type |
| --- | --- | --- |
| 0 | 00000000–07FFFFFF (128 MB RAM) | WB |
| 1 | F0000000–F1FFFFFF (lower half of AGP aperture) | **UC** |
| 2 | F2000000–F3FFFFFF (upper half of AGP aperture) | WC |
| 3 | FC000000–FCFFFFFF (card memory, BAR0) | WC |
| 4 | FEEA0000–FEEBFFFF | WB |
| 5 | FFF00000–FFFFFFFF (BIOS) | WP |
| 6, 7 | free | |

  Default type is UC. PAT is not default: entries 0–3 (and likewise 4–7) are WB, **WC**, UC-, UC
  (entry 1 defaults to WT), so someone reprogrammed PAT in the system and a page with PWT 1, PCD 0
  would be WC regardless of MTRR (unknown who). Texture heap and list buffer pages have the same PAT
  entry (PCD 1, PWT 0, i.e. UC-), so type follows MTRR: heap in MTRR1 is UC, list buffers in MTRR2
  are WC, card memory in MTRR3 is WC. `vgartd.vxd` sets WC on lower half of aperture in code and
  provides reservations from it with WC flag (as DirectDraw reserves heap with ISWC). Tecra state
  is the opposite; unknown who set it (BIOS, Windows MTRR manager, or another driver).
- **MTRR1 = WC trial (20.12.2026, confirmed by measurement).** `TRIDMSR.VXD` gained code 2: change
  type of one variable MTRR per Intel procedure (CLI, CR0.CD, WBINVD, CR3, MTRRdefType.E = 0 during
  write), only with exactly expected base, mask, and type; `MTRRRD wc` / `MTRRRD uc`. With MTRR1 WC:

| Measurement | MTRR1 UC | MTRR1 WC |
| --- | ---: | ---: |
| WCTEST `a`, 4 B word writes to 160 AGP textures | 65 MB/s | 543 MB/s |
| WCTEST `a`, writes to same address | 16 million/s | 413 million/s |
| D3DBENCH `a`, 20 upload (1 MB textures per frame) | 24.1 ms | 10.0 ms |
| D3DBENCH `a`, 3 filltex | 20.8 ms | 20.0 ms |
| D3DBENCH `a`, other 18 scenes | | unchanged (±1%) |

  Uploading 1 MB to an AGP texture thus costs about 1.7 ms instead of 15.7 ms, less than to card
  memory (8.2 ms at about 195 MB/s). After the trial MTRR1 was restored to UC; MTRR, PAT, and CR0
  match pre-trial readout. Image and stability during longer WC use have not been checked.
- **What permanent enablement would do:** faster texture uploads only in games that keep textures in
  AGP (after filling about 15 MB in card): level loading and streaming during play, not FPS in a fixed
  scene. Possible route: HAL loads `TRIDMSR.VXD` at `DriverInit` and changes MTRR1 when exact current
  layout matches. Risk: unknown whether anything in F0000000–F0BFFFFF (12 MB below heap) requires UC.
  This is not a clock or timing change. ICD keeps textures in card memory (docs/09), so OpenGL is unaffected.
- **`[new] agpwc` option** (20.12.2026, default 0, docs/29): on every `DriverInit` in `new` mode,
  HAL loads `TRIDMSR.VXD` from `C:\WINDOWS\SYSTEM`, reads MTRR1, and changes type to WC only with base
  F0000000, mask FE000800, and type UC or WC; otherwise leaves layout unchanged. Result in
  `C:\TRIDHAL.LOG`. “AGP textures WC” control on “3D Driver” tab. Disable with `agpwc=0` and restart
  Windows. Tested on Tecra 20.12.2026: after restart first `DriverInit` (with MTRRRD) returned
  `agpwc 1, MTRR1 base f0000001`, MTRRRD shows MTRR1 WC, D3DBENCH `a` `upload` 24.1 → 9.7 ms,
  remaining 19 scenes within 3% (`filltex` 20.8 → 20.1 ms); logs in `work/results/agptex/`.
  3DMark 2000 with `agpwc=1` and `PCIRetryOff` (20.12.2026): 1668 points, same as before both changes;
  HAL log shows `agpwc 2` (MTRR1 already WC) on subsequent `DriverInit`. Texture uploads do not limit
  3DMark score (`work/results/3dm/agpwc1.txt`).

### D8. CPU in `DrawPrimitives2` and research (P3)

- 0.19 µs per triangle in original, 4–12% of 3DMark time: does not improve FPS in games waiting for chip.
- Path C (vertices fetched by chip) was slower and hung the chip; no evidence of T&L in rev. 63 (docs/12, docs/17).

### D9. Need for Speed III: where the frame time goes and what to do about it (25 December 2026)

The game uses Direct3D 5 (`drivers\dx5\dx5a.dll`) at 1024×768 with the user's graphics settings unchanged. It was measured during
a race (`tools/tecra/nfs3/d3dprof.py`); recorded frames were then replayed on the Tecra in variants (`mkframe.py`, `FRAMEBENCH.EXE`
under the watchdog). The replayed frame takes 35.2 ms and the game measured 35.6 ms, so the variants represent the game well.

**The graphics chip is the limit (certain).** It is busy 99.3–99.8% of the time. The CPU needs 8–12 ms per frame and spends the
rest waiting in `Flip`.

| Run | Average frame | 95% of frames below | Longest | Waiting in `Flip` |
| --- | --- | --- | --- | --- |
| 16 bpp, driving, 8 s | 34.7 ms (28.8 fps) | 43.9 ms | 48.6 ms | 78% |
| 32 bpp, 45 s | 64.4 ms (15.5 fps) | 78.1 ms | 87.6 ms | 82% |

The "stutter every few seconds" is not caused by single long frames. It is a drop to 12–13 fps lasting 2–3 seconds at 32 bpp, during
which almost only the chip time grows (certain). In the driving recordings a frame grows from 2.2 to 2.8 screens of pixels and from
1,700 to 2,900 triangles when more objects are visible; that this also explains the drops in the 32 bpp run is likely.

**The game returns to 32 bpp by itself.** A 16 bpp mode chosen in the menu lasts until the game exits; after the next start
`config.dat` (0x16AC) contains 32 again. The cause is not known.

**Chip time by part of the frame** (ms; from differences between variants, therefore approximate):

| Part of the frame | typical, 16 bpp | heavy, 16 bpp | race start, 32 bpp |
| --- | --- | --- | --- |
| Color Clear | 1.7 | 1.8 | 3.6 |
| Z Clear | 3.6 | 3.6 | 3.5 |
| Geometry and state | 1.4 | 1.1 | 2.5 |
| Layers without Z: sky and ground, clouds, gauges | 10.0 | 10.1 | 17.6 |
| Cars (two passes) | 3.5 | 2.3 | 4.5 |
| Road and surroundings | 15 | 26 | 29 |
| **Total** | **35.2** | **44.6** | **60.6** |

**Where the losses come from (certain, from the command lists):**

- **The Z buffer is 32-bit even with 16 bpp color** (0x2C28 = `0x…23000`: pitch 4096, format 2). The driver reports
  `dwDeviceZBufferBitDepth` = 0x500 (16 and 32), and the game takes the deepest one regardless of color depth.
- **Alpha blending is enabled for almost everything**, including opaque surfaces (0x2C04 = `0x029C85C2`), so the chip reads the
  target needlessly. About 1.5–1.7 of 2.4–3.0 screens have a vertex alpha of 255.
- The original driver's queue is full under this load: the chip draws one frame while three wait. A steering input therefore reaches the screen after
  about 5 frame times: about 180 ms at 16 bpp and 300 ms at 32 bpp (from the queue length measured in [44](44-nfs3-d3d-plan.md); latency itself was not measured).

**Measured gain** (chip ms per frame, best of three runs):

| Variant | typical, 16 bpp | heavy, 16 bpp | race start, 32 bpp |
| --- | --- | --- | --- |
| today | 35.2 | 44.6 | 60.6 |
| Z16 | 28.8 | 35.6 | 52.0 |
| Z16, sky and ground without blending | 27.0 | 33.8 | 47.6 |
| Z16, everything with alpha 255 without blending | 23.2 | 28.3 | 40.7 |
| same plus mipmaps | 22.1 | 26.6 | 39.5 |
| same without the color Clear | 20.4 | 24.9 | 35.9 |

The fourth row is an upper bound: it assumes that textures drawn with alpha 255 have no transparent areas. The recording does not
contain texture contents, so the share of trees, fences and similar objects is unknown.

**Implementation plan** with the analysis of the original code, the changes, risks and verification: [44](44-nfs3-d3d-plan.md).

## 4. Order

1. D0.0 (AGP fields), D0.1–D0.4 (custom lists, about 1–2 days), and D0.5 (3DMark breakdown).
2. D1 and D2 based on D0 results, then D3.
3. D4–D6 as next steps; D5 as user options.

Criteria: 3DMark 2000 Pro batch runs (two runs, score and tests separately), D3DBENCH, and `shots-orig`
captures with no differences for items that do not change the image, stability loop with GDI and DOS switching.
Goal: TNT2 M64 level in 3DMark (about 1900–2000 points, +15–20%).
