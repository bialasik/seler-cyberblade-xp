# Trident CyberBlade XP – driver development dossier

Dec 11, 2026 · @marcin

## Key findings

The Tecra 8200 contains a PCI 1023:9910 rev 63 chip (subsystem 1179:0001), with 16 MB of external SDRAM on AGP 4x. It is a mobile version of the Blade XP core: two pixel pipelines, DirectX 6/7-class 3D, and 2D based on the older TGUI design.

- **No public XP register documentation exists.** 2D information comes from XFree86/X.org code (Alan Hourihane, 2003) and Linux `tridentfb`. Nothing is known about the 3D registers.
- **XP has no 2D acceleration under Linux/X11 today.** XP's XAA code stopped working when XAA was removed from the X server in 1.13 (2012), and EXA for XP was never written. This is the cheapest and most reliable gain.
- **`tridentfb` accelerates only fills and copies on XP.** The CPU draws console text because color expansion is missing.
- **3D exists only in Trident/Toshiba Windows drivers (2000–2001).** The Mesa `trident` driver never worked and was removed in Mesa 7.7. Custom 3D means reverse engineering the Windows driver.
- **Memory bandwidth is the ceiling.** The bus width in the Tecra needs checking: Toshiba says “64-bit,” catalogs say 128-bit. In 3D, fewer waits and DMA are more likely to help than rasterization tricks.
- **Reference point:** 3420 points in 3DMark99 on the Tecra 8200, while Half-Life “didn't really work” (measurement from an article on Habr).

Target system: Windows 98. The work plan is in a separate page: Plan: Windows 98

## Chip identification

Your unit is `PCI\VEN_1023&DEV_9910&SUBSYS_00011179&REV_63`. Desktop Blade XP, Blade T16, and Blade T64 chips also use ID 0x9910, so sources name it in different ways.

| PCI ID | pci.ids | Linux `tridentfb` | X.org `trident` | Notes |
| --- | --- | --- | --- | --- |
| 1023:9910 | CyberBlade/XP | CyberBladeXPm8 | BLADEXP → “CyberBladeXP” when subsystem vendor ≠ 0x1023 | Your chip (rev 63) |
| 1023:9930 | CyberBlade/XPm | CyberBladeXPm16 | none | mobile variant, little data |
| 1023:9960 | CyberBlade XP2 | none | none | confirmed in Toshiba's INF for XP2 |
| 1023:8820 | CyberBlade XPAi1 | CyberBladeXPAi1 | CYBERBLADEXPAI1 | integrated version, also [Satellite A20/A25 VBIOS with M1672](18-xp2-and-viewport-6077.md) |
| 1023:2100 | CyberBlade XP4m32 | none | CYBERBLADEXP4 (EXA) | different generation (XP4, DX8) |
| 1023:2200 | XGI Volari XP5 | none | XP5 (EXA) | XP4 successor |

How the X.org driver distinguishes 0x9910 variants (`trident_driver.c`):

1. Subsystem vendor ≠ 0x1023 → “CyberBladeXP,” `IsCyber` flag (your vendor is 0x1179, Toshiba).
2. Subsystem vendor = 0x1023 and SR5D bit 0 = 0 → “BladeXP.”
3. Otherwise CR1F and CRC1 distinguish “BladeT64” from “BladeT16.”

Naming discrepancies to know about:

- Toshiba simply says “Trident XP,” while the Windows INF says “Trident Video Accelerator CyberBlade-XP (Toshiba).”
- `tridentfb` calls 0x9910 “XPm8,” but `iscyber()` returns 0 for it. LCD panel detection therefore works only with the `fp=1` parameter.
- vgamuseum gives CyberBlade XP the code “9900.” Desktop Blade XP chips were designated 9980, later replaced by Blade T64 (9970).

Memory is detected through register CR1F (SPR): value 0x0C means 16 MB. Codes 0x02/0x06/0x08/0x0A/0x0C are XP-specific, while 0x0E refers to CRC1 (20–32 MB).

## Toshiba Tecra 8200 configuration

The Tecra 8200 (2001) combines an Intel 815EM chipset with a discrete Trident chip on AGP 4x and 16 MB of its own SDRAM. The integrated 815EM graphics is not used.

| Component | Value | Source |
| --- | --- | --- |
| CPU | Mobile Pentium III 750/850/900 MHz or 1 GHz, SpeedStep, 100 MHz FSB | [TAIS spec sheet](https://macdat.net/files/pdf/toshiba/specsheets/tecra_8200.pdf) |
| Chipset | Intel 815EM | TAIS spec sheet |
| Graphics | “Trident XP,” 64-bit graphics accelerator with BitBLT engine | TAIS spec sheet |
| Video memory | 16 MB external SDRAM | TAIS spec sheet |
| Bus | AGP 4x, 66 MHz | TAIS spec sheet |
| Panel | 14.1-inch TFT, XGA (1024×768) or SXGA+ (1400×1050), up to 16M colors | TAIS spec sheet |
| External monitor | up to 1024×768@85 Hz in 16M colors; 1280×1024@85, 1400×1050@60, and 1600×1200@75 only in 64K colors | TAIS spec sheet |
| TV-out | NTSC/PAL, RCA connector | TAIS spec sheet |
| DVD | software decoding (InterVideo WinDVD) | TAIS spec sheet |
| Factory OS | Windows 98SE, NT 4.0, or 2000 | TAIS spec sheet |

Practical notes:

- Toshiba specifies a “64-bit graphics accelerator,” while catalogs (vgamuseum) attribute a 128-bit bus to CyberBlade XP. This is a key performance difference and needs to be verified on the board.
- The BIOS setup cannot be opened at startup. Panel image scaling is changed with `TSETUP.EXE` and a restart ([Habr](https://habr.com/en/articles/683438)).
- Scaling non-native modes is poor, with duplicated lines. The Habr article's author recommends DOS without scaling.
- For the SXGA+ panel, the X.org driver has a `Display1400` option. `tridentfb` recognizes only panels up to 1280×1024 from GR52.

## Specifications and architecture

For the discrete mobile XP, see [Trident's November 2001 brochure](12-tnl.md) (`cyberbladexp.pdf`, pp. 1–2). It covers the chip family. It does not specify the revision or configuration of this particular Tecra. The XP catalog values below come from that brochure unless another source is cited.

| Parameter | CyberBlade XP (mobile) | Blade XP (desktop) | Blade T64 (desktop) |
| --- | --- | --- | --- |
| Process | 180 nm, 1.8 million gates | 0.25 µm ([Tom's Hardware, 2001](https://www.tomshardware.com/reviews/computex-2001-exclusive,335-4.html)) | 0.18 µm, 1.8 million gates ([brochure](https://vgamuseum.info/images/doc/trident/bladet64_specs.pdf)) |
| Core clock | up to 166 MHz, unmeasured in Tecra | 166 MHz (Tom's, [iXBT](https://www.ixbt.com/video/0701i-video-bladexp.html)) | 143 MHz (Tom's); brochure: up to 166 MHz |
| Memory bus | 64 or 128 bits, up to 166 MHz | 128-bit | 64-bit, up to 166 MHz |
| Memory | up to 32 MB, 16 MB SDRAM in Tecra | 16 or 32 MB SDRAM; iXBT: 32 MB, 6 ns, 166 MHz | up to 32 MB SDRAM/SGRAM |
| Pipelines / texturing | 2 independent 128-bit pipelines, up to 4 textures per clock according to manufacturer | no data | 2 independent 128-bit pipelines |
| Fill rate | 332 Mpix/s, 1328 million texel accesses/s | 333 Mpix/s (iXBT) | 332 Mpix/s, 1328 Mtex/s |
| API | DX7 hardware interface, DX8 software interface, OpenGL ICD 1.0/1.2 | no OpenGL in VI 2001 (Tom's) | DX7 hardware interface, OpenGL ICD 1.0/1.2 |
| RAMDAC | 270 MHz, `tridentfb` allows 350 MHz | 300 MHz (Tom's) | 230 MHz |
| T&L | Trident claims adaptive division with CPU; tested 9910 HALs do not expose HW T&L ([doc 12](12-tnl.md)) | no data | “adaptive division of T&L with CPU” |
| Video | MPEG-2/DVD, YUV conversion, scaling | MC (Tom's) | MC/IDCT, DXVA, planar YUV |

The T64 brochure also promises 16/24/32-bit Z/W, 8-bit stencil, trilinear and anisotropic filtering, texture compression, and cube mapping. This is marketing for one family member, not a CyberBlade XP measurement.

### Where the hardware ceiling lies

With SDR SDRAM on a 64-bit bus at 100 MHz, bandwidth is 800 MB/s; at 128 bits, it is 1.6 GB/s. This is an estimate: the memory clock in the Tecra is unknown, and X.org suggests 60–132 MHz values for this family (CR28).

Panel refresh consumes some bandwidth: about 94 MB/s for 1024×768, 16 bpp, 60 Hz and about 353 MB/s for 1400×1050, 32 bpp, 60 Hz. A 16-bit pixel with Z read and write costs about 6 bytes, excluding textures.

On the 64-bit variant this yields roughly 100–120 Mpix/s, clearly below the catalog 332 Mpix/s. Conclusion: 16 bpp, lower resolution, and careful Z use matter more than anything on the rasterization side.

### Performance measured by others

- Tecra 8200: 3420 points in 3DMark99. That's about 3× ATI Rage Mobility M and about one-third lower than Intel Extreme Graphics in the ThinkPad R31 ([Habr](https://habr.com/en/articles/683438)).
- HP Pavilion with CyberBlade XP: few applications recognized the chip as a 3D device; Quake III was an exception ([AnandTech forum](https://forums.anandtech.com/threads/trident-xp4.873448/)).
- Desktop Blade XP: iXBT expected Riva TNT2 Pro-class performance and noted image errors in 3DMark2001 and no 32-bit color in Serious Sam.

## Programming: apertures, unlocking, and extended registers

The chip has two PCI apertures and a classic VGA register file with Trident extensions, also accessible through MMIO. Everything below comes from `tridentfb` and X.org code, not manufacturer documentation.

- **BAR0:** linear framebuffer (X.org masks address with `& 0xFFFFFFF0`).
- **BAR1:** MMIO (mask `& 0xFFFFC000`). X.org maps 128 KB (0x20000) for 3D chips.
- **VGA registers in MMIO:** at the same offsets as I/O ports (0x3C4, 0x3CE, 0x3D4…), when MMIO is enabled.

Unlock sequence from `tridentfb` (`enable_mmio`):

1. Reading SR0B switches the sequencer to “new mode.”
2. SR0E (NewMode1) = 0x80 disables write protection.
3. SR11 (Protection) = 0x92.
4. CR39 (PCIReg) |= 0x01 enables MMIO; bits 1–2 enable read and write bursts.

The pixel clock (VCLK) is set by a PLL with formula f = 14.31818 MHz × (N+8) / ((M+2) × 2^K). On chips with “new clock code,” SR18 = N (8 bits), and SR19 = M (6 bits) | K << 6.

| Register | Name in code | Meaning for XP |
| --- | --- | --- |
| SR09 | RevisionID | chip revision |
| SR0B / SR0D / SR0E | OldOrNew / NewMode2 / NewMode1 | extended mode, unlocking |
| SR11 | Protection | 0x92 = writes allowed |
| SR16 / SR17 | MCLKLow / MCLKHigh | memory PLL, but only on chips without SGRAM |
| SR18 / SR19 | ClockLow / ClockHigh | pixel clock PLL |
| SR5D bit 0 | — | distinguishes BladeXP from T16/T64 |
| SR7A, SR7D | — | cleared for overlay on chips from BladeXP onward |
| CR1F | SPR | memory size (0x0C = 16 MB) |
| CR1E bit 5, CR27 bits 0–2 | CRTCModuleTest, CRTHiOrd | high bits of framebuffer start address |
| CR21 bit 5 | LinearAddReg | enables linear framebuffer |
| CR23 bit 7 | New32 | packed 32 bpp for XP (together with CR38 \| 0x20) |
| CR28 bits 0–2 | — | selects MCLK for “SGRAM” chips: 60/78/90/120/66/83/100/132 MHz |
| CR29 bits 4–5 | AddColReg | pitch bits 8–9 (CR13 holds bits 0–7) |
| CR2A bit 6 | InterfaceSel | set for every mode |
| CR2F bit 4 | Performance | `tridentfb` sets this for all chips except XP |
| CR36 | GraphEngReg | 0x80 enables graphics engine |
| CR37 | I2C | DDC: SDA\_IN bit 0, SCL\_OUT bit 1, SDA\_OUT bit 3, SCL\_IN bit 6 |
| CR38 | PixelBusReg | 0x00 / 0x05 / 0x29 / 0x09 for 8/16/24/32 bpp |
| CR3A | DRAMControl | bits 4 and 5 for Cyber chips |
| CR40–CR50 | Cursor\* | hardware cursor |
| CR56 / CR57 | PreEndControl / PreEndFetch | fetch data into display FIFO |
| GR33 bit 4 | FPConfig | LCD panel active |
| GR31 | CyberEnhance | number of panel lines |
| GR52 / GR53 | VertStretch / HorStretch | stretching (bit 0), centering (bit 7), panel size (GR52 bits 4–5) |
| GR5A / GR5C | BiosNewMode1/2 | BIOS mode for chips from BladeXP onward |
| GR5D | BiosReg | X.org writes 8 for BladeXP, `tridentfb` writes 0 — discrepancy to check |

CR28 is the most interesting register for performance because it selects the memory clock. X.org code only reads it. Increasing the clock is overclocking: it risks instability and heat in a laptop.

## 2D engine

The XP 2D engine is programmed through MMIO starting at 0x2100, using a layout similar to TGUI 9440/96xx but with its own quirks. It also differs from the Blade3D/CyberBlade i1 engine (registers 0x2100–0x210C, 0x2144). XP support was written by Alan Hourihane (copyright notice from 2003). The XFree86 4.2.1 man page still said the XP series was not accelerated because its specification had not been released.

| Offset | Width | Name in code | XP use |
| --- | --- | --- | --- |
| 0x2120 | 8 | GER\_STATUS / STATUS | bit 7 = busy; writing 0x00 resets the engine after timeout |
| 0x2124 | 8 | GER\_COMMAND / OLDCMD | 0x01 = BitBLT; 0x04 (Bresenham) only in disabled code |
| 0x2125 | 8 | BLADE\_XP\_GER\_OPERMODE | bpp in bits 0–1, pitch code in bits 2–3, bit 6 set by drivers (meaning unknown) |
| 0x2126 | 8 | — | initialized to 3, meaning unknown |
| 0x2127 | 8 | GER\_FMIX | ROP3 |
| 0x2128 | 32 | GER\_DRAWFLAG / DRAWFL | operation flags, see below |
| 0x2134 | 32 | — | transparency key color for copies |
| 0x2138 | 32 | DEST\_XY / OLDDST | **X in upper 16 bits, Y in lower** (opposite of TGUI) |
| 0x213C | 32 | SRC\_XY / OLDSRC | same as above |
| 0x2140 | 32 | DIM\_XY / OLDDIM | (width << 16) \| height, **no “−1”** (TGUI uses w−1, h−1) |
| 0x2150, 0x2154 | 32 | — | probably source and destination stride: pitch << (18 + log2 bytes per pixel) |
| 0x2158 | 32 | — | foreground color (fill, pattern) |
| 0x215C | 32 | — | mono pattern background color |
| 0x2180, 0x2184 | 32 | — | 8×8 mono pattern (2 DWORDs) |

DRAWFLAG values used for XP: 0x4000 (SOLIDFILL), 0x0004 (SCR2SCR), 0x0200 (XNEG), 0x0100 (YNEG), 0x0020 (PATMONO), 0x1000 (transparent pattern background), 3 << 16 (transparency by key), and 7 << 18 (for pattern).

`tridentfb` calculates the pitch code in 0x2125 using `pitch << (bpp >> 3)` (pitch in pixels): 512 or 8192 → 0x00, 1024 → 0x04, 2048 → 0x08, 4096 → 0x0C. Bits 0–1 are 0/1/2/3 for 8/16/32/24 bpp; the exact semantics are uncertain. With acceleration enabled, X.org allowed only pitch 1024, 2048, 4096, or 8192 pixels for XP. With a 1400×1050 panel, this means a 2048-pixel pitch and a large amount of invisible memory.

### What existing drivers do

| Operation | X.org XAA (`xp_xaa.c`) | `tridentfb` |
| --- | --- | --- |
| Rectangle fill | yes | yes |
| Horizontal and vertical lines | yes (as fill) | no |
| Screen-to-screen copy | yes; transparency key code exists, but NO\_TRANSPARENCY flag disables it | yes |
| 8×8 mono pattern | yes | no |
| Bresenham and dashed lines | code exists, disabled (“TO DO for the XP”) | no |
| CPU-to-screen color expansion (text) | code exists, disabled (“Needs fixing”) | no |
| Synchronization | after **every** operation | before each operation |

Two observations from the code are worth checking on hardware:

- Disabled color expansion writes to `(CARD32 *)IOBase + 0x2160`. Pointer arithmetic gives byte offset 0x8580, not 0x2160. This may be why it says “Needs fixing.” Blade3D uses a data port at MMIO + 0x10000.
- `tridentfb` writes the ROP as a 32-bit value at odd address 0x2127 and writes 0x2125 again after the command. This works on x86 but suggests trial-and-error development.

In 2005, someone tried to run this code on XP4, as reported on the xorg list. The result was no display, a hard hang, and blitter timeouts ([thread](https://lists.freedesktop.org/archives/xorg/2005-May/007780.html)). For custom code, plan for remote access (SSH, serial port) and a hard engine reset.

## 3D engine

There is no public information about CyberBlade XP 3D registers. The only 3D code was written for Windows drivers, and the open-source attempt never worked.

### Open-source status

- Alan Hourihane started a DRI driver “for some Trident chips.” Part of Mesa went into Mesa CVS, while DRM and DDX were on the `trident-0-0-2` branch in DRI CVS ([DRI wiki](https://wiki.freedesktop.org/dri/Trident/)). The page does not say which chip was the target.
- Mesa commit description: “Still nowhere close to usable, the DDX isn't DRI-aware and there's no DRM” ([commit](https://gitlab.freedesktop.org/Sterophonick/mesa/-/commit/46a35b2284211e2c068c4c37f8bd3aced240e47a)). Files: `trident_context.c`, `trident_state.c`, `trident_vb.c`, `trident_dd.c`, `trident_tris.c`.
- Mesa 7.7 (2009) removed the s3v and trident drivers “because they never worked” ([Debian changelog](https://github.com/EMGD-Community/mesa/blob/master/debian/changelog)). The code is in Mesa history (≤ 7.6, `src/mesa/drivers/dri/trident`) and is worth examining as a starting point. Its contents were not analyzed in this dossier.

### Closest documented relative: CyberBlade i1

CyberBlade i1, integrated into VIA Apollo PLE133 (VT8601A), has full 2D, 3D, overlay, and MC/IDCT documentation ([datasheet](https://www.parkytowers.me.uk/thin/wyse/9450xe/vt8601.pdf), [vgamuseum](https://www.vgamuseum.info/index.php/cpu/item/703-via-ple133-vt8601-trident-blade3d)). It is a Blade3D generation, so use it as a guide to structure, not as an XP register map.

| Offset (GEbase = MMIO + 0x2100) | Register (CyberBlade i1) |
| --- | --- |
| 0x00–0x0C | Parameter Source 1/2, Destination 1/2 |
| 0x20 / 0x24 | engine status / control |
| 0x30 / 0x3C | attribute and primitive type (setup engine) |
| 0x40–0xFF | sequential load area |
| 0x44 / 0x48 / 0x4C / 0x50 | drawing command / ROP / Z function / texture function |
| 0x54 / 0x58 | clip windows 0 and 1 |
| 0x60–0x78 | colors, color key, pattern |
| 0x7C / 0x80 | alpha / alpha function |
| 0xA0 / 0xA8 / 0xAC | texture control / palette / limits |
| 0xB0–0xBF | command list control unit |
| 0xB8–0xC4 / 0xC8–0xD4 | stride and base of destination buffers 0–3 / source buffers 0–3 |
| 0xD8 | Z buffer base |
| 0xDC–0xFC | mipmap level bases 0–8 |
| MMIO + 0x10000–0x1FFFF | data port |

i1 engine features from the datasheet: vertices in IEEE float32, mipmaps 0–8, internal Z in 25.8 format, eight Z comparison functions. The setup engine requires Y-monotone polygons and has triangle size limits. There are also bus-master and AGP command list registers (I/O 0x2210 and 0x2300–0x23B0, including command list start and size at 0x2340/0x2344).

The fact that XP 2D uses a TGUI-style layout instead of i1 registers suggests that the XP engine was redesigned. The 3D map therefore has to be recovered from the Windows driver.

### What to check in Windows before reverse engineering

- Direct3D capabilities include HW T&L, textures per pass, texture and Z formats, and filtering. The discrepancy between the XP brochure and the HAL is discussed in [document 12](12-tnl.md).
- OpenGL extensions and version from the ICD (`glGetString`).

## Video: overlay and DVD

Open drivers use only an overlay with packed YUV. Hardware MC/IDCT and planar YUV, promised in brochures, are not used anywhere outside Windows.

- **Xv in X.org:** native YUY2/UYVY formats. The CPU converts YV12/I420 (`xf86XVCopyYUV12ToPacked`) before copying to video memory.
- **Flags for 0x9910:** `VID_ZOOM_INV`, `VID_OFF_SHIFT_4`, and double line buffering for wide sources. Color key is sent to sequencer registers through `VIDEOOUT`.
- **Manufacturer claims:** Toshiba lists YUV conversion, scaling, DirectVideo, and DirectMPEG ([Satellite Pro 4600 manual](https://music.manualsonline.com/manuals/mfg/toshiba/pro_4600_series.html?p=225)). The T64 brochure adds MC/IDCT, DXVA, and planar YUV acceleration.
- **DVD playback as shipped on the Tecra** used the WinDVD software decoder, so it probably did not use MC/IDCT either.

Supporting YV12 overlays could save a CPU conversion, while motion compensation could offload part of the decoding work. Both require reconstructing the register settings from the Windows driver.

## Existing drivers

Only the 2000–2001 Trident/Toshiba Windows driver supports the full range of 2D, 3D and video functions. Linux offers limited 2D acceleration on the console and none in current X11.

| Driver | Platform | 2D | 3D | Status |
| --- | --- | --- | --- | --- |
| Toshiba `t820vid8.exe` | Windows 98SE | full | Direct3D; Toshiba also lists OpenGL, but the package contains no OpenGL ICD (checked in files and INF; see “Windows 98 driver analysis”) | version and date unknown |
| Toshiba `t820vid2.exe` (v5.8125.22 according to [user's blog](http://blog.kr8.de/wiki-computerlonzo/)) | Windows 2000 | full | Direct3D, OpenGL ICD | 2001 |
| Toshiba `t820vidx.exe`, v6.4022-003.22 ICD, 5 Nov 2001 ([DriverGuide](https://www.driverguide.com/driver/detail.php?driverid=1720585)) | Windows XP | full | Direct3D, OpenGL ICD | latest for Tecra 8200 and Satellite Pro 4600 |
| Trident Blade-XP v5.8146 ICD, v6.4022-021 ICD | Windows 98/2000/XP | full | same | desktop; risk of laptop panel and TV support |
| `tridentfb` | Linux fbdev | fill and copy | none | in mainline, no color expansion for XP |
| `xf86-video-trident`, XAA `xp_xaa.c` | X11 | fill, copy, 8×8 pattern | none | dead since X server 1.13 (2012); removed from source 19 May 2024 |
| `xf86-video-trident`, EXA | X11 | none for XP (Blade and XP4/XP5 only) | none | — |
| Mesa `trident_dri` | Linux DRI | — | never worked | removed in Mesa 7.7 |

X server 1.13 removed XAA in 2012 ([commit log](https://cgit.freedesktop.org/~aplattner/xserver/log/hw/xfree86/xaa?showmsg=1)). On modern X11, XP therefore runs on shadowfb and the CPU handles all 2D.

### Windows driver files (reverse engineering targets)

The file roles below are inferred from their names and types; no source describes them.

| System | File | Likely role |
| --- | --- | --- |
| Windows 98 | `trid9910.drv` | 16-bit display driver |
| Windows 98 | `trid9910.dll` | 32-bit DirectDraw/Direct3D HAL |
| Windows 98 | `tvdd9910.vxd` | mini-VDD |
| Windows 98 | `tguimm.vxd`, `thotkey.vxd` | multimedia/overlay, function keys |
| Windows 2000/XP | `tridxpm.sys` | miniport |
| Windows 2000/XP | `tridxp.dll` | display driver with DirectDraw/Direct3D |
| both | `tridicdf.dll` | OpenGL ICD |

Sources for file lists: [Win9x package](https://www.driverguide.com/driver/detail.php?driverid=117477) and [Blade-XP v5.8146 package](https://www.driverguide.com/driver/detail.php?driverid=248085). Verify packages from driver sites before use: these are copies, not Toshiba distributions.

## Where to look for performance: work plan

The biggest gain for the least risk is 2D under Linux, where the starting point is no acceleration. 3D is a months-long reverse engineering project, and Windows has the least room for improvement.

1. **Take baseline measurements before writing anything.**
   - Register dump: SR09, SR5D, CR1F, CR28, GR33, GR52, and BARs from `lspci -vvv`.
   - Benchmarks: `x11perf -copywinwin500 -rect500` under X; 3DMark99/2000 and Quake III timedemo under Windows.
   - Memory bus width: count the SDRAM chips on the board or measure framebuffer write bandwidth.
2. **EXA for XP in `xf86-video-trident`/XLibre.** Port `Solid` and `Copy` from `xp_xaa.c` 1.4.0 and `tridentfb`. Synchronize in `WaitMarker`, not after every operation. Use pitch values from the X.org list (1024/2048/4096/8192 pixels) and the reversed X/Y order. Add 8×8 patterns later.
3. **Color expansion for text.** Check whether XP has a data port at MMIO + 0x10000 like Blade3D or at 0x2160. Then add `image_blit` to `tridentfb` and `UploadToScreen` to EXA.
4. **Command queue and DMA.** Check whether XP has equivalents of the i1 command list registers (I/O 0x2300–0x23B0). Working DMA through the 815EM AGP would reduce CPU cost for all operations. *Status 12 Dec 2026:* both i1 mechanisms are present. Bus-master command lists start at 0x2300, and a write queue in video memory is at 0x2F00–0x2F08, enabled by bit 22 of 0x2C04; under Win98 the queue works and cuts a blit in the HAL to about 1 µs (`docs/03`, `docs/05`).
5. **Reverse engineer 3D.**
   - Static analysis of `trid9910.dll` and `tridxp.dll` in Ghidra: look for writes at MMIO + 0x21xx and links to Direct3D DDI calls.
   - Dynamic analysis under Windows 98: trap MMIO pages (like Linux `mmiotrace`) or capture command buffers through a HAL proxy DLL.
   - Small test programs (one triangle, one texture, one Z mode) to map bits to functions.
   - Eventually, DRM/KMS plus a simple Mesa driver (OpenGL 1.x) or a simple custom 3D API for DOS.
6. **Windows without writing a driver.** Use the latest Toshiba driver for the target OS, Intel AGP driver for 815EM, games in 16 bpp and 640×480 or 800×600 without scaling. Small but immediate gain.

### Risks

- No documentation: every bit must be confirmed experimentally, and errors can hang the engine or the whole laptop.
- The panel, TV-out, and BIOS modes depend on Toshiba settings (GR5A/GR5C/GR5D, `TSETUP.EXE`). Mode programming can easily blank the LCD.
- Memory overclocking through CR28 is tempting, but risks instability and overheating in a 2001 laptop.

## Open questions

These answers change the plan, and most can be measured on your unit in an hour.

- [ ] Target OS: Windows 98 selected (11 Dec 2026), plan in “Plan: Windows 98.”
- [x] Memory bus width: 64 bits, no second port ([40](40-pipelines-and-memory-bus.md)).
- [x] Memory clock and core clock: both 133 MHz ([40](40-pipelines-and-memory-bus.md)).
- [ ] XGA or SXGA+ panel (GR52 bits 4–5, panel label)?
- [x] Direct3D capabilities, including T&L test through `TNLCAPS` ([docs/12](12-tnl.md)) and formats ([docs/03](03-win98-driver-analysis.md)).
- [x] Does XP have a command queue or DMA (equivalents of i1 I/O 0x2300–0x23B0)? Yes: bus-master command lists at 0x2300 as on i1, and the write queue in video memory used by i1 (0x23B0/0x23B4) is at 0x2F00–0x2F08 on XP, enabled by bit 22 of register 0x2C04 (`docs/03`, `docs/05`, 12 Dec 2026).
- [ ] Meaning of 0x2125 bit 6, 0x2126, and 0x2150/0x2154.
- [ ] Location of color expansion data port: 0x2160, 0x8580, or 0x10000?
- [x] Compare VBIOS version in Tecra RAM (C000:0000) with [image from system update 1.60](17-tnl-driver-and-vbios.md). Tecra has VBIOS 1.60; 1.70 differs only in sync polarity in one CRT mode, with no performance impact (20 Dec 2026).

## Sources

Source code (reviewed, state as of December 2026):

- Linux: [drivers/video/fbdev/tridentfb.c](https://github.com/torvalds/linux/blob/master/drivers/video/fbdev/tridentfb.c) and [include/video/trident.h](https://github.com/torvalds/linux/blob/master/include/video/trident.h)
- X.org: [xf86-video-trident](https://gitlab.freedesktop.org/xorg/driver/xf86-video-trident), reviewed via [XLibre mirror](https://github.com/X11Libre/xf86-video-trident): `trident_driver.c`, `trident_regs.h`, `trident_pll.c`, `trident_dac.c`, `trident_video.c`
- Removed XAA code for XP: [xp\_xaa.c in release 1.4.0](https://github.com/X11Libre/xf86-video-trident/blob/xf86-video-trident-1.4.0/src/xp_xaa.c) (removal commit: 4e39222, 19 May 2024)
- PCI IDs: [pci.ids](https://github.com/pciutils/pciids/blob/master/pci.ids)

Manufacturer documents:

- [Toshiba Tecra 8200 – TAIS spec sheet, rev. 2, 07/2001](https://macdat.net/files/pdf/toshiba/specsheets/tecra_8200.pdf)
- [Trident Blade T64 – product brief, 11/2001](https://vgamuseum.info/images/doc/trident/bladet64_specs.pdf)
- [VIA Apollo PLE133 VT8601A – datasheet (CyberBlade i1)](https://www.parkytowers.me.uk/thin/wyse/9450xe/vt8601.pdf)
- [Toshiba Satellite Pro 4600 – graphics specifications from manual](https://music.manualsonline.com/manuals/mfg/toshiba/pro_4600_series.html?p=225)

Unit identification and drivers:

- [ubuntuusers.de – Tecra 8200 lspci (rev 63)](https://forum.ubuntuusers.de/topic/xorg-conf-datei-fehlt/)
- [DriverIdentifier – Tecra 8200 scan (SUBSYS\_00011179&REV\_63)](https://www.driveridentifier.com/scan/toshiba-tecra-8200-driver/desktop/3DFF1FB747E94A0BA41B754F3A4AFA63)
- [DriverGuide – t820vidx.exe, v6.4022-003.22 ICD](https://www.driverguide.com/driver/detail.php?driverid=1720585)
- [DriverGuide – Win9x package (TRID22.INF)](https://www.driverguide.com/driver/detail.php?driverid=117477)
- [DriverGuide – Blade-XP v5.8146 ICD](https://www.driverguide.com/driver/detail.php?driverid=248085)
- [blog.kr8.de – Tecra 8200 configuration](http://blog.kr8.de/wiki-computerlonzo/)
- [linupedia.org – xorg.conf for Tecra 8200](https://linupedia.org/opensuse/Xorg_conf_Toshiba_Tecra_8200_mit_Trident_CyberBlade/XP_Onboardgrafikchip_unter_openSUSE_10_2)

Software history:

- [XFree86 4.2.1 man page – “XP series are NOT hardware accelerated”](https://man.netbsd.org/NetBSD-1.6.1/trident.4)
- [xserver: XAA removal, 10 Jul 2012](https://cgit.freedesktop.org/~aplattner/xserver/log/hw/xfree86/xaa?showmsg=1)
- [xorg mailing list, May 2005: XP4 acceleration attempts](https://lists.freedesktop.org/archives/xorg/2005-May/007780.html)
- [DRI Wiki: Trident](https://wiki.freedesktop.org/dri/Trident/)
- [Mesa: trident driver commit](https://gitlab.freedesktop.org/Sterophonick/mesa/-/commit/46a35b2284211e2c068c4c37f8bd3aced240e47a)
- [Debian: Mesa 7.7 changelog (trident removal)](https://github.com/EMGD-Community/mesa/blob/master/debian/changelog)

Reviews and measurements:

- [Habr – Toshiba Tecra 8200 (3DMark99, DOS, TSETUP)](https://habr.com/en/articles/683438)
- [vgamuseum – CyberBlade XP](https://www.vgamuseum.info/index.php/cpu/item/977-trident-cyberblade-xp)
- [Tom's Hardware – Computex 2001: Blade XP](https://www.tomshardware.com/reviews/computex-2001-exclusive,335-4.html)
- [iXBT – Trident Blade XP 32MB, 07/2001](https://www.ixbt.com/video/0701i-video-bladexp.html)
- [VOGONS – T&L discussion](https://www.vogons.org/viewtopic.php?p=850383)
- [AnandTech forum – CyberBlade XP in HP Pavilion](https://forums.anandtech.com/threads/trident-xp4.873448/)
