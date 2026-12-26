# Testing on the Tecra

Test bench plan: a real Tecra 8200 on the local network, without a serial debugger. This covers the stage where we change only the HAL (`trid9910.dll`), while the original `.drv` and VxD remain in place.

## Goal

One iteration should take about 2 minutes and require no hands-on work. The Mac builds the DLL, sends it to the Tecra, the Tecra restarts, runs the tests automatically, and sends results back. A person touches the laptop only if the system hangs: power it off and on; scripts handle the rest.

Time estimate (to be measured): build a few seconds, transfer under one second, Windows 98 restart about 45–60 s, control test about 30 s.

## Components

| Component | Location | Role |
| --- | --- | --- |
| `tecractl.py` | Mac, `tools/tecra/` | Python, standard library only. Each invocation opens a TCP port, waits for agent, and executes a command; `putdir` sends a whole directory over one connection, `watch` receives heartbeat and events over UDP and saves them to `work/results/`, while `calls` summarizes that capture separately for each test marker. Protocol described in script header |
| `TAGENT.EXE` | Tecra, `C:\TRIDTEST\`, source in `tools/tecra/agent/` | C, MinGW, Win32 and Winsock 1.1, no CRT. Starts with system, connects to Mac and runs tasks: upload file, download file, run program with timeout, set HAL mode, replace file at startup, reboot. Creates shared memory with counters and event ring (`tools/tecra/tridev.h`); `STATS` returns proxy counters, `HALEVENTS` enables events from each callback |
| `desk.py`, `DESK.EXE` | Mac, `tools/tecra/`, and Tecra, source in `tools/tecra/desk/` | live view and control of the screen: open windows with their text, a screenshot, clicks and keys; the watched program keeps running (below) |
| `fakeagent.py` | Mac, `tools/tecra/` | Python mock agent for checking `tecractl.py` without laptop |
| HAL | `hal/` | on first `DriverInit`, chooses mode from `C:\TRIDTEST\HAL.INI`; in `measure` mode measures original callback times in shared memory read by agent |
| `DDTEST.EXE` | Tecra, source in `tools/tecra/bench/` | simple windowed DirectDraw test: fill, copy, Lock, `GetBltStatus`, blit with CPU work in background, blit to one surface while Locking another, color-keyed copy and correctness checks by readback (fill, copy, source key, destination key), on 256×256 surfaces in video memory; timings from `QueryPerformanceCounter` to file, markers in ring |
| `D3DBENCH.EXE` | Tecra, source in `tools/tecra/bench/` | Direct3D 7 test: 19 scenes (Clear, fill, triangles from app memory, indexed, from vertex buffer, strips, small and large triangles, texture Lock, back buffer Lock, texture changes, small textures and mipmapped textures; list in “3D diagnosis”), full-screen 640×480×16 with Flip or windowed; times to file, marker before each test, optional frame dumps to BMP, and in windowed mode comparison after each test of on-screen window with render buffer. Options described in `d3dbench.c` header. `ddraw.h` and `d3d.h` headers are in mingw-w64 |
| `ENGTEST.EXE` | Tecra, source in `tools/tecra/bench/` | experiments with 2D engine over MMIO (N1 questions from `docs/06`): register reads, status bit transitions during fill, overlapping copy, blits without extra 1×1 operations, second operation after bit 31, write to 0x216C, NOVSYNC via CR51 bit 2 (test h), video memory write queue (test q). Gets MMIO and framebuffer addresses from proxy shared memory (`measure` or `new` mode). Each test runs while screen surface is locked (Win16Mutex), so GDI does not program engine concurrently |
| `FLIPTEST.EXE` | Tecra, source in `tools/tecra/bench/` | full-screen 640×480×16 with one back buffer: Flip with and without vsync, 2D frame (fill and 50 sprites) with and without vsync, Flip with Lock, `GetFlipStatus`, image correctness after Flip, 2D frame with source-keyed sprites (test 8), 2D frame with 1 ms CPU work before Flip (test 9); third argument selects tests |
| `LISTTEST.EXE` | Tecra, source in `tools/tecra/bench/` | command list packet costs: borrows free AGP buffer from original ring (only when ring empty and HAL version known), writes its own list (NOPs, register writes, sequences) and starts it like original; measures start-to-transfer-and-idle completion. Runs while screen surface locked, restores buffer contents |
| `W16TEST.EXE` | Tecra | kernel32 Win16Mutex functions (numbers 93, 96–98, `hal/w16lock.h`): `_ConfirmWin16Lock` result without lock, after enter, recursively, while main surface locked; cost of enter/leave pair |
| `STATESWP.EXE`, `g1map.py` | Tecra and Mac | sweep Direct3D 7 states to describe 3D engine (`docs/08`): marker, set state, triangle, restore, triangle for each state; `g1map.py` compares `CAPDUMP` list capture to register changes before first and second triangle |
| `CAPDUMP.EXE`, `capdec.py` | Tecra and Mac | capture original command lists: proxy with `[hal] capture=KB` (`tecractl.py hal-new --capture KB`) copies words added by original to ring after each callback into shared memory (`tools/tecra/tridcap.h`, up to KB per test marker); `CAPDUMP` writes it to file, `capdec.py` on Mac decodes packets (per-test summary, register writes, packet dump). Copying from AGP memory slows tests, so timings come from a run where the capture limit is already exhausted |
| `GDISTRES.EXE` | Tecra, source in `tools/tecra/bench/` | GDI alongside another test program: starts it as child process and meanwhile draws in its own foreground window (fills, copies, text, pixels), checking results by readback. Skips samples in obscured areas because Win98 `GetPixel` returns the obscuring window's pixel there, not an error |

The agent connects to the Mac, not the other way around. Nothing needs to be opened on the Tecra, the agent returns after reboot, and the Mac makes decisions.

We do not use network shares. Windows 98 knows only SMB1, and macOS built-in file sharing no longer supports it (probable). Homebrew Samba could be configured that way, but it is an extra service and the agent already transfers files. The agent is enough for manual copying.

### The Tecra's screen, live: `desk.py`

For installers, games and anything else that may show a message. One call takes about a second: it runs the given steps, prints the windows with their texts and buttons, and saves a screenshot to `work/results/desk/`, also from a full-screen game. The program on the Tecra keeps running, so the next call can answer a question. There is no need to guess the steps in advance or to start over.

```
python3 -I tools/tecra/desk.py                                     # what is on the screen now
python3 -I tools/tecra/desk.py 'start=C:\GAME|SETUP.EXE' wait=20   # returns when something appears
python3 -I tools/tecra/desk.py 'click=Next >' wait=30              # a button by its label
python3 -I tools/tecra/desk.py only=GAME.EXE key=13 still=20,3     # a key for this game only
```

- **`wait=S`** ends when the list of windows, their text or the screen mode changes, after S seconds at the latest.
- **`only=PROGRAM.EXE`** lets the mouse and keys through only while that program is in the foreground. Without it, keys meant for a game that failed to start end up on the desktop.
- **Game menus** are not Windows windows, so they are clicked at a point (`at=X,Y`), each time after looking at the screenshot. Loading times vary, and a blind series of clicks can end up on "Exit".
- Keys go through a VxD (`KEYINJ.VXD`), so DirectInput games see them too. Only `new` mode knows which buffer a full-screen game is showing. In the other modes GDI takes the screenshot and may show another buffer, and `still` does not work.
- **Direct3D games that use Flip:** the screenshot always reads the first buffer, because the address of the one on screen goes to the hidden 0x2F10. If the chip is drawing into that buffer, the screenshot has an unfinished frame that is not on the screen (26 Dec 2026, Carmageddon 2: 1 of 6 screenshots).
- The remaining steps are described at the top of `tools/tecra/desk/desk.c`.

### MS-DOS mode: `dos.py`

The same for plain DOS, needed for DOS games with Glide (V7 in [43](43-glide-plan.md)). `DAGENT.COM` (`tools/tecra/dos/dagent.c`, 33 KB of memory) stays resident under the running program and answers over UDP from the network card, timer and RTC interrupts, so a game does not have to give up the CPU. It programs the Intel 8255x network card itself, without a packet driver. The Mac builds the picture from the VGA registers and video memory while the program is paused.

```
python3 -I tools/tecra/dos.py enter                                # from Windows to MS-DOS mode, no reboot
python3 -I tools/tecra/dos.py 'run=C:\WOLF3D|WOLF3D.EXE' pause=5    # start, show the screen, the program keeps running
python3 -I tools/tecra/dos.py key=enter pause=1                    # a key and a new screenshot
python3 -I tools/tecra/dos.py mouse=on                             # mouse driver, before a game that needs one
python3 -I tools/tecra/dos.py mouse=320,100,l                      # move the cursor and click the left button
python3 -I tools/tecra/dos.py kill quit=90                         # end the program, continue to Windows
```

- **Entering without a reboot.** `enter` starts the shortcut `DAGENT.PIF`, which is set to MS-DOS mode: Windows shuts down and comes back after `quit`. The boot menu does not appear. `DESK.EXE` opens the shortcut; `START.EXE` left a DOS window behind, and Windows asked whether to close it. For the switch, `DOSSTART.BAT` gets one line that immediately restores the original from the copy `DOSSTART.SAV` (`dosback.bat`).
- **Entering with a reboot.** `install` (once) adds a line to `AUTOEXEC.BAT` (backup `AUTOEXEC.DAG`), and `enter=reboot` leaves a one-time marker and reboots. This gives a clean DOS, but `BOOT.INI` picks Windows XP after 30 s, so somebody has to choose Windows 98 in the menu.
- **When the Mac goes silent** for 10 minutes (`limit=`), the agent closes the program, switches the graphics engine off and returns to Windows. It reboots only when explicitly asked to (`limit=600,reboot`), two minutes later, if the program cannot be closed.
- **VESA modes.** Screenshots also work in the CyberBlade XP's linear modes (8–32 bpp), even when the program flips buffers with register 0x216C and the VGA ports are silent because MMIO is on.
- **Mouse.** MS-DOS mode has no mouse driver, and some games do not start without one. `DMOUSE.COM` (`dmouse.s`) stands in for it on INT 33h. The Mac writes the position and buttons, and the next timer tick passes them to the game. The position is in the units the game asked for; `mouse=` prints their range. It does not handle a real mouse, and `quit` removes it from memory so that Windows does not pick it up in DOS windows.
- **Checked on the Tecra (24 Dec 2026):** 2.6 ms per request, also during a game, 270 KB/s write, 370 KB/s read, Wolfenstein 3D (real mode, split screen) and the Doom 1.9 shareware (protected mode, DOS/4GW): menus, movement, a shot, leaving the game, and `kill` in the middle of it. Entering MS-DOS mode without a reboot takes 5–28 s and returning to Windows 21–23 s. Also checked: a screenshot of VESA mode 640×480×16, the mouse in Archimedean Dynasty, and `kill` of a game that draws with the 3D engine (the next program works).
- **Checked only in the emulator:** what happens after the Mac goes silent.
- **Registers after `kill`.** A killed game does not clean up, so the agent switches off the engine, the gamma table (SR99 bit 0), the chip's bus mastering (CR3A bit 5) and the disabled wait for the screen refresh (CR51 bit 2) for it. Windows does not restore the last one: games then ran without vsync, which spoiled the measurements (Pandemonium 99 fps instead of 49).
- **Somebody has to press Enter after the return.** Windows shows its logon window and waits, and the agent starts only after that. Ping and port 139 answer earlier. So do all DOS tests in one visit.
- **The return failed once (24 Dec 2026).** After 50 minutes of Glide library tests and games the screen stayed black with only Caps Lock lit. The same session repeated in full, and every return after it, worked. The probable cause is a keyboard left in the middle of a command that sets its LEDs (below). Before leaving, the agent now has the BIOS set them again.
- **Keys and keyboard LEDs (certain).** A program that sets the LEDs sends 0xED, waits for 0xFA and sends their state. A key injected over the network at that moment spoils the command: the Tecra's controller drops it or takes the key for the LED state (Enter lights Caps Lock). The agent therefore waits 8 ms after the last write to the keyboard.
- **The command also gets lost without the agent** when a program writes without waiting for the controller: about two in a hundred in a test without any injected keys. Archimedean Dynasty does this on every change between the menu and a mission, and then waits for 0xFA forever on a dark screen. At the Tecra, Num Lock helps, because the BIOS then sends a command of its own (checked with a test program, 2 times out of 3; the space bar does not help). From the Mac the agent does it: after 50 ms it gives the program its 0xFA, and `dos.py` prints how many times it had to.
- **Do not flood the keyboard controller with commands.** A test that sent such malformed commands without a pause, together with injected keys, stopped the Tecra completely; only the power button helped.
- **Protected mode.** DOS/4GW passes the network card's interrupts on to real mode, so the agent works the same way: in 300 requests during Doom the CPU was in real mode every time. Other extenders (CWSDPMI, PMODE/W) have not been checked. DOS/4GW and DOS/32A free their XMS memory themselves after `kill` (checked in the emulator with HimemX).
- **Sound.** The Yamaha chip is not set up in this mode, so start games without sound (Doom: `-nosound`).
- **A program that disables interrupts and hangs** stops the agent too. Only the power button helps then.
- **Full-screen DOS during Direct3D.** `python3 -I tools/tecra/dosswitch.py -g -n 7 -d 1 -s 45` opens `FSDOS.COM` on the screen seven times while `BLTTEX.EXE` draws and checks the picture; `-m orig` does the same with the original HAL ([46](46-direct3d-plan.md), section 3k).
- **Without the Tecra.** `tools/tecra/dos/emu.py` runs DAGENT in QEMU on the Mac and passes the same steps to `dos.py`. There is no CyberBlade XP in there, so it is good for checking the tools, starting games and testing Glide calls (`make -C glide/dos fake`), not for pictures from the 3D engine.

**Do not use the ICH2-M TCO timer to reset the Tecra (certain).** In a test on 24 Dec 2026 the reset from the timer worked, but afterwards the Tecra stopped at `_` before the boot menu, also after a manual reset. It started again only after the AC adapter was unplugged and the battery removed. The second-timeout flag (`SECOND_TO_STS`, TCOBASE+0x06 bit 1) is on standby power and survives switching off. That this flag blocks the start is probable. Cutting the power also set the clock back to 1 Jan 2000, because the RTC battery is flat: after that, set the date and check the BIOS settings.

### HAL modes

One `trid9910.dll` file. The proxy reads mode (`[hal] mode=` in `C:\TRIDTEST\HAL.INI`, set by `tecractl.py hal-mode`) once, at first `DriverInit`. HAL then remains loaded in `DDHELP.EXE` for the whole session, so changing mode requires reboot.

| Mode | Action |
| --- | --- |
| `orig` (default, also if file is missing) | forwards everything to original (`tri9910o.dll`) |
| `measure` | original, but each callback is wrapped in timing (subsection below); command list capture from AGP buffer may be added later |
| `new` | like `measure`, but our code handles selected callbacks (`hal/newhal.c`, project in `docs/06`); replacement groups enabled by `[new]` section in `HAL.INI` (`tecractl.py hal-new [--off blt,lock,flip,status]`); if original version is not 6.50.6046, proxy behaves like `measure`. `stats` marks our callbacks with a star and shows G, MMIO, framebuffer, and AGP addresses |

### `measure` mode

Immediately after original `DriverInit`, the proxy (`hal/measure.c`) walks callback tables referenced by `DDHALINFO` in DirectDraw data (P, 16:16 address in G+0x72; `DDHALINFO` at P + 0x18 and P + 0x1E4): `DDHAL_DDCALLBACKS`, `DDHAL_DDSURFACECALLBACKS`, `DDHAL_DDPALETTECALLBACKS`, `DDHAL_DDEXEBUFCALLBACKS`, `D3DHAL_CALLBACKS`, and `GetDriverInfo` field. It replaces each pointer into original code section with a wrapper assigned its own slot (64 slots; same original address = same slot). Tables returned by original only through `GetDriverInfo` (`D3DCallbacks3` with `DrawPrimitives2`, `D3DCallbacks2`, `MiscellaneousCallbacks`, `Miscellaneous2Callbacks`) are wrapped by `GetDriverInfo` after original returns. Only callback tables themselves are replaced: original has no constant section, so e.g. pointer to mode table in `DDHALINFO` also points into code section and must not be changed. A second `DriverInit` (it arrives twice) refills tables in P, so wrapping repeats each time.

The wrapper measures call duration with RDTSC and atomically adds to shared memory counters: call count, total and maximum cycles, number of errors (`ddRVal` != `DD_OK`, for callbacks with known data layout), and `DDERR_WASSTILLDRAWING` separately. When agent enables events (`tecractl.py hal-events on`), each call also appends a `TRIDEV_T_CALL` record (`tools/tecra/tridev.h`); `DrawPrimitives2` includes command buffer length and vertex count, Lock, Blt, and Flip include flags and `ddRVal`. Ring has 4096 records, so events can be lost under dense calls; counters cannot.

Read with `tecractl.py stats` (table: calls, total time, average and max in µs based on measured CPU frequency, errors); `--reset` zeros counters after reading, `--save` writes raw data to `work/results/`. Typical run: `stats --reset`, test program, `stats --save`.

Cycle counter stops while CPU sleeps, so a callback that waited through `Sleep` would be underreported. Original waits for chip by active polling (`docs/03`), so its timing is reliable (probable).

HAL never calls Winsock or writes files during callbacks. Callbacks can run under Win16Mutex and must be short. Events go into shared section ring; the agent, a separate process, sends them.

## Replacing DLL without MS-DOS mode

A loaded DLL cannot be overwritten in Windows 98 (probable). So the agent:

1. writes new file as `C:\WINDOWS\SYSTEM\TRID9910.NEW`;
2. appends to `C:\WINDOWS\WININIT.INI`, in `[rename]` section, line `C:\WINDOWS\SYSTEM\TRID9910.DLL=C:\WINDOWS\SYSTEM\TRID9910.NEW`;
3. restarts. `WININIT.EXE` performs the replacement at startup, before Windows starts. This is the standard Windows 9x mechanism for replacing files in use (certain).

Once, the agent uses the same method to save original as `TRI9910O.DLL` and leaves a backup in `C:\TRIDTEST\ORIG\`.

Check in first session whether anything loads HAL during startup. If not, agent can replace the file just after startup, before first DirectDraw use, without `WININIT.INI`.

## Hangs

1. **Run marker.** Before a test agent creates `C:\TRIDTEST\RUNNING` (with `FlushFileBuffers`), removes it after test. If marker exists after startup, previous run hung. Agent then sets mode to `orig`, reports hang to Mac, and does not start tests automatically. Nothing uses DirectDraw before agent, so after a hang system always boots with original.
2. **Live events over UDP.** They survive a hang up to last packet sent. Log file on Tecra is only backup because after hard hang write cache loses its tail.
3. **Heartbeat.** Agent sends last HAL event number every second. If system is alive but app is stuck in HAL, Mac sees which callback. Assumption: separate 32-bit agent process does not need Win16Mutex (to check).
4. **Timeouts in new HAL.** Every wait loop has a limit. On limit, HAL logs event with status register values (0x2120, 0x2370, 0x2800) and returns error instead of hanging.
5. **Faster boot after hard power-off.** In `MSDOS.SYS`: `AutoScan=0` (no ScanDisk), `BootDelay=0`, `Logo=0`.
6. **Optional: remote power.** Laptop without battery, network-controlled outlet, and Wake-on-LAN. Check whether Tecra starts through Wake-on-LAN after power loss. Without this, a hang means holding power button and switching it on again.
7. **Chip watchdog.** `GPUWD.EXE` (`tools/tecra/bench/gpuwd.c`) runs in the background and checks that the chip is not standing still (the same rule as in the ICD, [07](07-opengl.md), “Resetting the chip after a hang”). When it is, the watchdog saves the registers and resets the engine in the same order as Glide (`gpureset.h`), so the game and Windows go on. `START /M GPUWD.EXE file seconds [limit_ms]` starts it (default limit 1000 ms), `GPUWD.EXE check` confirms with exit code 0 that it is running, and `GPUWD.EXE stop` ends it. **Every test that can stop the chip runs under it**, in every run of a series, and the game starts only after a successful `check`. On 24 Dec 2026 Quake 2 was started without it, hung, and the Tecra needed the power button. The ICD now has a reset of its own, as Glide does, so the watchdog is the second safety net. A limit of 8000 ms lets the ICD act first. On hangs caused on purpose the watchdog worked 61 times out of 61.

For worse failures, Windows 98 startup menu (F8) remains: Safe Mode with VGA driver or command prompt only, then restore `TRID9910.DLL` backup or registry (`scanreg /restore`).

## Measurements

- **Clock.** Cycle counter (RDTSC), calibrated at start of each run against `QueryPerformanceCounter`, with CPU busy. On Tecra, cycle counter stops when idle CPU sleeps: during `Sleep(500)` it advanced 3.76 million cycles, meaning CPU worked less than 1% of time (measured). So total test times and anything waiting on chip use `QueryPerformanceCounter`. Cycle counter only for short sections where CPU definitely runs (e.g. callback cost without wait).
- **SpeedStep.** Pentium III-M changes frequency, and cycle counter changes with it. Run tests on AC power with CPU set to fixed full speed in Toshiba tools. Agent records measured frequency in each result, and Mac rejects runs where it changed.
- **Background quiet.** Screen saver, sleep (APM), Task Scheduler, and tray programs disabled. Sleep was nevertheless enabled and interrupted Quake 3 run (13 Dec 2026), so from version 5 agent blocks sleep and display blanking itself (`SetThreadExecutionState` with `ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED`, for agent lifetime).
- **Repeats.** Each measurement 5 times; Mac calculates median and spread. Each result has DLL hash, git commit, HAL mode, and registry settings.
- **Configuration order.**
  1. original without proxy;
  2. proxy in `orig` mode to measure its cost;
  3. `measure` mode;
  4. registry switches, e.g. `VertexBufEnable` = 1;
  5. later `new` mode.
- **Test program** measures separately:
  - fill and triangle throughput on paths A, B, and C;
  - texture and vertex buffer Locks during frame (item 1 in loss table in `docs/03`);
  - Clear and Flip;
  - state changes;
  - GDI operations (BitBlt, text, lines) on desktop and with D3D window open (item 7).
- **Period benchmarks** optional, run manually and rarely: 3DMark2000 for D3D, WinBench 99 for GDI.

## Image correctness

`D3DBENCH` with `s` option saves last frame of each test to `C:\TRIDTEST\D3Dn.BMP` (16 bpp with color masks). Capture uses render buffer Lock just before Flip, so depends on HAL Lock; GDI capture is not available full-screen. Original reference images are in `work/results/shots-orig/` (12 Dec 2026, visually checked). Pixel comparison with tolerance and difference image will be added with `new` mode.

## First session: results (12 Dec 2026)

- Agent runs on Windows 98 SE 4.10.2222 A (Tecra: 128 MB RAM, 2 GB free on C:). Commands, file transfer, replacement through `WININIT.INI`, reboot, and autostart from `HKLM\...\Run` all work (certain).
- After startup no HAL is loaded and `DDHELP.EXE` is not running, so agent can set HAL mode before first DirectDraw use (certain for this startup).
- Reboot with DHCP: 160 s, about 2 minutes waiting for lease. Static address being prepared.
- Cycle counter stops when idle (see “Measurements”).
- HAL proxy (`hal/build/trid9910.dll`, 4096 B) deployed with `deploy-hal`: Windows starts normally, original beside it as `TRI9910O.DLL` (certain).
- First DirectDraw use (`dxdiag /t`): `DriverInit` arrived **twice** with same context `0x0377:0x67F6`, returning `0x803119D0` both times. Both modules are in `DDHELP.EXE`: original at 0xB00B0000, proxy at 0xB0400000 (certain). `DXDIAG.TXT` is missing although program exited with code 0 after 2.4 s (to check).
- **Tecra has a different driver than analyzed in `docs/03`.** Active `Display\0001` entry: “Trident Blade XP /ICD”, 6.50.6077-020 from 15 Nov 2001 (`TriddtICD.inf`, files version 4.12.01.2319, `MatchingDeviceId` `PCI\VEN_1023&DEV_9910&SUBSYS_99101023`). It has OpenGL ICD (`TRIDICDF.DLL`, `OpenGLdrivers` key). `VGARTD.VXD` identical to Toshiba package, while `TRID9910.DLL`, `TRID9910.DRV`, `TVDD9910.VXD` differ (HAL is 527,360 B instead of 415,232 B). Context `0x67F6` suggests G structure lies at a different DGROUP offset than 0x652A in version 6.50.6046 (probable). This driver was force-installed: its INF matches `SUBSYS_99101023`, while Tecra card says `PCI\VEN_1023&DEV_9910&SUBSYS_00011179&REV_63` (certain, from `HKLM\Enum\PCI`). I replaced it with Toshiba driver; see “Changing driver”.
- Reboot with static address still takes a long and uneven time. Agent starts about 19 s after Windows starts, but its connections get no response and UDP heartbeats do not reach Mac until 77 s, 288 s, or 462 s after Windows startup (three reboots); on fourth agent connected 22 s after startup (whole reboot 38 s). `tecractl.py reboot` now measures ping: in the 77 s run, Tecra began responding to ping 2 s before agent connection. Cause is therefore network, not agent (certain). Mac is on Wi-Fi, Tecra wired. Hypothesis: Tecra takes a long time to resolve Mac hardware address because broadcast ARP requests are lost on their way to Wi-Fi (probable; static ARP entry on Tecra or putting Mac on wired network will resolve). Resolution (12 Dec 2026): after manually powering Tecra on, agent got error without code at each attempt for 400 s (133 attempts), then connected one second after Mac sent ping to Tecra. Tecra finds Mac only after Mac contacts it (certain as to behavior; mechanism, e.g. Mac Wi-Fi sleep, unknown). So `tecractl.py` pings Tecra every 2 s while waiting for agent; `tecractl` reboot already did this earlier (ping measurement).

## First measurements: `DDTEST` (12 Dec 2026)

Toshiba driver, 1024×768 at 16 bpp, CPU 847 MHz, 256×256 surfaces in video memory, application-side time per operation (`QueryPerformanceCounter`, medians not calculated yet, one run each):

| Test | proxy `orig` | proxy `measure` |
| --- | --- | --- |
| Blt fill | 161.8 µs | 162.4 µs |
| Blt copy | 496.5 µs | 497.2 µs |
| Lock + Unlock | 16.5 µs | 17.2 µs |
| Blt fill + Lock | 178.6 µs | 179.2 µs |
| `GetBltStatus` | 0.3 µs | 0.6 µs |

- Wrapper overhead is about 0.3 µs per call (certain for these measurements).
- `measure` counters: 2500 Blt calls took 735 ms total in HAL vs about 740 ms in app, average 294 µs, max 820 µs. Blt therefore waits for its own work to finish; fill + Lock is exactly the sum of both (certain).
- Lock: 1002 calls, average 15.2 µs in HAL, always returned `DDHAL_DRIVER_NOTHANDLED` (`CALL` events). Original does no computation, only waits for chip idle; DirectDraw calculates surface address (certain). Unlock and `GetBltStatus` take about 0.1 µs each.
- `GetDriverInfo`: 16 calls, 3 errors, i.e. GUIDs unknown to original (expected). Wrapped functions: 17 at `DriverInit`, 7 from `GetDriverInfo`.
- All `CALL` events arrived, no losses, for about 5500 calls in 0.9 s; `DDTEST` markers are in place.

## Direct3D measurements: `D3DBENCH` (12 Dec 2026)

Toshiba driver, proxy in `measure` mode, CPU 847 MHz, 640×480 at 16 bpp, 16-bit Z buffer, 256×256 textures at 16 bpp. Desktop in windowed mode is 1024×768. One run per configuration, 100 frames per test; per-frame time from `QueryPerformanceCounter`, including completion of chip work at end of test. Panel refresh is 60 Hz (vsynced Flip gives exactly 16.66 ms per frame).

| Test | full-screen, Flip without vsync | full-screen, Flip with vsync | window, Blt to screen |
| --- | --- | --- | --- |
| 1 clear | 1834 µs (545 fps) | 16,418 µs | 3670 µs (272 fps) |
| 2 fill: 8 × whole screen, no Z | 11,130 µs (221 Mpix/s) | 16,823 µs | 13,155 µs (187 Mpix/s) |
| 3 filltex: same with texture | 20,009 µs (123 Mpix/s) | 33,315 µs (30 fps) | 23,321 µs (105 Mpix/s) |
| 4 tris: 2000 triangles, 20 × `DrawPrimitive` | 4177 µs (479k/s) | 16,656 µs | 7974 µs (251k/s) |
| 5 itris: same, `DrawIndexedPrimitive` | 4197 µs (477k/s) | 16,656 µs | 7023 µs (285k/s) |
| 6 vb: same from vertex buffer | 4215 µs (474k/s) | 16,657 µs | 9775 µs (205k/s) |
| 7 texlock: Lock texture mid-frame | 16,656 µs (60.0 fps) | 16,654 µs | 19,249 µs (52 fps) |
| 8 state: 500 texture changes, 1000 triangles | 11,096 µs (90 fps) | 16,658 µs | 14,949 µs (67 fps) |

Callback breakdown (`CALL` events, `tecractl.py calls`), full-screen without vsync, per frame:

| Test | `DrawPrimitives2` | Flip | Texture Lock | Lock at test end |
| --- | --- | --- | --- | --- |
| clear | 1 × 67 µs | 1672 µs | – | 7.7 ms |
| fill | 1 × 35 µs | 10,606 µs | – | 44 ms |
| filltex | 1 × 38 µs | 19,099 µs | – | 80 ms |
| tris | 22 × 80 µs (300 vertices) | 1443 µs | – | 20.5 ms |
| itris | 22 × 13 µs (200 vertices, 300 indices) | 3306 µs | – | 16.6 ms |
| vb | 2 × 987 µs (6000 vertices in one, max 5.2 ms) | 8 µs | – | 8 ms |
| texlock | 22 × 19 µs | 16 µs | 15,018 µs | – |
| state | 2 × 1444 µs (4.5 KB commands) | 6772 µs | – | 46 ms |

Findings:

- **Full-screen: queue up to 4 frames.** `DrawPrimitives2` and Clear do not wait for chip, and Flip waits only when queue already has 4 frames; Lock at test end drains entire queue (certain: with vsync it takes exactly 66.6 ms = 4 × 16.67 ms, with filltex 133 ms = 4 × 33.3 ms). CPU and chip therefore work in parallel, and Flip waits for free queue slot. Cost: up to 4 frames of image latency. In vb test the wait is in `DrawPrimitives2` (large batch waits for free command buffer), not Flip (probable).
- **Full-screen: all tests are chip-limited.** tris, itris, and vb give same ~4.2 ms per frame, although CPU cost of `DrawPrimitives2` differs sixfold (80 µs per 100 non-indexed triangles, 13 µs with indices); difference only appears as longer Flip. Clear 640×480 (color and Z) takes chip about 1.8 ms, so 2000 triangles of 10×10 px take about 2.4 ms, around 1.2 µs per triangle on path B (probable). To determine whether this is triangle setup or command list fetch: compare with `VertexBufEnable` = 1 and shorter vertex format.
- ~~A texture change costs chip about 16 µs.~~ **Wrong conclusion, corrected 13 Dec 2026** (see “3D diagnosis”): 8 ms of 11.1 ms is 10×10 px triangles with whole 256×256 texture and no mipmaps (about 8 µs each); texture change itself costs 1.7–2.2 µs.
- ~~Full-screen texture Lock takes about 15 ms and waits for refresh.~~ **Wrong conclusion, corrected 13 Dec 2026:** in texlock test, 2000 triangles were drawn with same 256×256 texture reduced to 10×10 px, about 16 ms of chip work per frame; Lock waited for that work, and regular ~16.67 ms intervals were its time, not refresh (panel is 60.6 Hz, i.e. 16.5 ms). After test fix, D3D Lock costs 0.2–0.8 ms per frame.
- **Window: everything is synchronous.** Each `DrawPrimitives2` waits for its chip work to finish (in fill 10.9 ms per call, as much as whole frame work), and screen Blt takes 2.2 ms and also waits. Lock at end of test takes 17 µs, so nothing remains queued (certain). CPU and chip never work in parallel: windowed tris 8.0 ms per frame vs 4.2 ms full-screen. Why `DrawPrimitives2` waits only windowed needs code inspection (condition based on render target or DirectDraw object in GDI cooperation mode).
- **Where vertices come from** (`D3DHALDP2_*` flags in events, proxy since 12 Dec 2026): `DrawPrimitive` with 300 app-memory vertices is passed by DX7 runtime without copying (flags 0x09: `USERMEMVERTICES` and `SWAPCOMMANDBUFFER`); small calls with 6 vertices (fill, filltex, state, texlock rectangle) are copied into driver's own vertex buffer and passed with command buffer (0x0C: `SWAPVERTEXBUFFER` and `SWAPCOMMANDBUFFER`, sometimes `REQVERTEXBUFSIZE`). App vertex buffer (vb test) arrives with flag 0x08. `VIDMEMVERTEXBUF` never appears, so all vertex buffers are in system memory (certain for this program).
- **Cause of synchronous windowed behavior** (certain, code and measurement): ContextCreate (0xB00BEDE0) treats context as full-screen (+0x284 field) only if render target size matches screen mode. In other contexts, Clear (0xB00F7DE0) and EndScene (`D3DRENDERSTATE_SCENECAPTURE` = 0, function 0xB00BDCAE) close command list, submit pending work, and wait for chip idle; Clear does so before and after fill. Window frame events show this directly: Clear `DrawPrimitives2` 1.4 ms, 20 triangle calls at 13 µs without waiting, then 12-byte EndScene call 3.2 ms (2000 triangles work), then Blt 2.2 ms.
- Reference frame captures: `work/results/shots-orig/` (“Image correctness”). Raw events in `work/results/`: `udp-20261212-155552.bin` (full-screen), `udp-20261212-155950.bin` (vsync), `udp-20261212-160226.bin` (window).

### Registers at Lock and Flip (12 Dec 2026)

With events enabled, proxy also records registers 0x2120, 0x2370, and 0x2800 on entry and exit of Lock and Flip (`TRIDEV_T_REGS` event); `tecractl.py trace FILE --mark N` shows test events in order. Full-screen:

- **tris:** Flip sees list transfer (0x2370 = 0x100) and active chip (0x2800 bit 31), waits 1.3–2 ms for idle and submits next list; on exit 0x2120 = 0xA4.
- **texlock:** Flip sees idle chip (0x2800 = 0xA4AA8AFF) and returns after 14 µs. Immediately after, texture Lock sees transfer in progress, waits about 15.4 ms for it to finish and chip idle; subsequent Lock exits are 16.66–16.68 ms apart, exactly refresh interval. Register 0x2120 bit 2 is set on entry and exit.
- `BladeXP.dat` profile with `OperationFlags` = 1 (Lock without wait) or 2 for `D3DBENCH` window class did not change Lock time (14.9 ms), although window was foreground when device was created (`D3DBENCH` records it). File removed.
- Note about earlier runs with `s` option: capture was included in test time (about 2 ms per frame, 600 KB disk write). Fixed; results without `s` are fine.

### `VertexBufEnable` = 1 (12 Dec 2026)

**Correction, 19 Dec 2026.** [6046 list capture](25-tnl-vertexbufenable-6046.md) showed enabling the option alone does not prove path C executed. Times below are for the setting. Attribution to specific packets and assumption that all frames are correct remain unconfirmed.

Value “1” in `Display\0001\tCONFIG` (string; HAL reads it at `DriverInit`, so reboot required). Full-screen without vsync:

| Test | default | `VertexBufEnable` = 1 |
| --- | --- | --- |
| fill | 11.1 ms | 88.2 ms (includes one hang, below) |
| filltex | 20.0 ms | 20.1 ms |
| tris, itris | 4.2 ms | 4.2 ms |
| vb | 4.2 ms | 29.3 ms |
| state | 11.1 ms | 26.1 ms |

- After enabling, tris and itris do not change. For vb, `DrawPrimitives2` with 6000 vertices takes 11.7 ms instead of 1 ms; state test 10.4 ms instead of 1.4 ms.
- In each of three runs, chip hung once, in fill test: a `DrawPrimitives2` or Flip call took about 7 s. This is the 5-million-read limit in wait loop 0xB00BE9D9, after which HAL resets engine through hidden registers 0x2F40–0x2F50 (certain as to code; probable this limit triggered). Image after hang is correct: captures of all eight tests are byte-identical to captures without setting.
- Conclusion: original path C is not a ready-made gain. New driver must redesign it; before relying on it, determine why hardware fetch is so slow (buffer location, AGP mode) and what hangs chip on large triangles.
- Time field in `CALL` event is 32-bit, so calls longer than about 5.07 s are truncated; `calls` marks them “≥”, full total is in `stats` counters.

Setting removed after measurements (`C:\TRIDTEST\VBOFF.REG`); Tecra returned to defaults.

## `new` mode, N0 stage, and `ENGTEST` (12 Dec 2026)

**N0 on Tecra.** `new` mode skeleton (original version check, switches, counting D3D contexts in ContextCreate and ContextDestroy wrappers) gives same times as original: `DDTEST` 162.2 / 496.4 / 17.3 µs, full-screen `D3DBENCH` `tris` 4.2 ms, `fill` 11.2 ms, `texlock` 16.6 ms. Shared memory addresses: G 0x8031158A, MMIO 0xCC95C000, framebuffer 0xCCD9C000. G+0x10D field (start of AGP area) is zero (to explain in N2 stage). G+0x5E = 0x74E0, so 2D command word has bit 16 but not bit 17. Reboot after deployment took 35 s.

**`ENGTEST`** (desktop 1024×768×16, two 512×256 surfaces in video memory, `new` mode):

| Test | Result |
| --- | --- |
| a, registers | 0x2128–0x215C can be written and read (certain). GDI state: 0x2150 = 0x20000000 (screen, pitch 2048 B), last command 0x5A010101. Idle: 0x2120 = 0x04, 0x2800 = 0x84AA8AFF, 0x216C = 0x06000000 |
| b, 512×256 fill trace | from command write: 0x2800 = 0x04AA88FF (bits 31 and 9 clear) and 0x2120 = 0x84 (bit 7 set), then after 304 µs back to 0x84AA8AFF and 0x04. Bit 0 of 0x2800 stays set throughout. Fill runs at about 860 MB/s |
| c, overlapping copy | 300×200 shifted by (8, 4) in four directions within one surface, with 0x2128 = 4: no bad pixels. Chip chooses direction itself (certain for these cases) |
| d, no 1×1 blits | 300 random fills and 300 random copies, each checked by readback: no error. Without D3D context, original's extra blits are unnecessary (certain for these cases) |
| g, second operation after bit 31 | bit 31 sets after 302–304 µs, at end of fill, not earlier; second operation (64×32) finishes 6–7 µs later; 20/20 correct. Bit 31 = 2D engine idle (certain); bit 9 clears with it and sometimes returns a little later |
| e, write 0x216C = 0x06000000 | 0x2120 bit 2 clears immediately and returns after 5.9 ms, i.e. at next refresh. Bit 2 = no pending display-start change (certain) |
| h, NOVSYNC through CR51 bit 2 | CRTC register 0x51 initially 0xE0; access through VGA port mirror in MMIO (G+0x62 bit 26 set, G+0x62 = 0x0581F471). After writing 0x216C, with bit 2 = 0, 0x2120 bit 2 returns after 6019 µs; with bit 2 = 1, after 94 µs. CR51 bit 2 = display-start change without waiting for refresh (certain). Test restores initial value |

Did not run test `f` (second operation without any wait): it could hang chip; one operation in flight at a time (wait for bit 31 before next write) is sufficient for N1.

## `new` mode, N1a stage: Blt, Lock, GetBltStatus (12 Dec 2026)

Our code does fill and SRCCOPY copy at 16 bpp through MMIO and returns without waiting for operation completion. Lock waits only for an operation on same surface or pending Flip. Outside D3D, original is switched to MMIO by G+0x56 bit 18 (`docs/06`). `DDTEST` got three tests: 6 (fill and 150 µs CPU work), 7 (fill A and Lock B), and 8 (fill and copy correctness checked by readback).

| `DDTEST` test | original | N1a |
| --- | --- | --- |
| Blt fill 256×256 | 161.7 µs | 152.4 µs |
| Blt copy 256×256 | 497.1 µs | 485.3 µs |
| Lock+Unlock | 16.9 µs | 1.9 µs |
| Blt fill + Lock | 179.6 µs | 154.9 µs |
| GetBltStatus | 0.6 µs | 0.5 µs |
| Blt fill + 150 µs CPU | 316.0 µs | 157.2 µs |
| Blt to A + Lock B | 179.4 µs | 151.2 µs |
| correctness (8) | 0 bad pixels | 0 bad pixels |

- CPU work is fully hidden behind chip work (test 6: 157 µs instead of 162 + 150). Lock on surface the chip is not using costs 1.9 µs instead of 17 µs. In tight blit-only loop, gain is only 2–6% because chip is bottleneck; comes from removing 1×1 blits and shorter handling.
- `D3DBENCH` after N1a (original under D3D, switching bit 18 at ContextCreate and ContextDestroy) works full-screen and windowed with original times; captures of all eight tests are byte-identical to original captures. `DDTEST` after `D3DBENCH` has N1a results again, so original returns to MMIO after final ContextDestroy.
- `stats` during `DDTEST`: Blt average 202 µs in callback because in tight loop each Blt waits for previous operation; Lock average 50.7 µs (Lock on surface in use waits for blit completion).

## `new` mode, N1b stage: Flip, GetFlipStatus, and `FLIPTEST` (12 Dec 2026)

Our Flip writes display start to 0x216C and returns. If previous change has not reached display (0x2120 bit 2 = 0), it returns `DDERR_WASSTILLDRAWING`; with `DDFLIP_WAIT`, runtime retries the call. `DDFLIP_NOVSYNC` toggles CRTC 0x51 bit 2 before the write, like original. Blt to buffer being removed from display by Flip waits for change to take effect; without `DDBLT_WAIT`, returns `DDERR_WASSTILLDRAWING`. With original Flip (`hal-new --off flip`), every buffer in chain waits this way.

**`FLIPTEST.EXE`** (`tools/tecra/bench/fliptest.c`): full-screen 640×480×16, screen and one back buffer, 32×32 sprite off-screen. Third argument selects tests (e.g. `FLIPTEST file 1 45`), because with CALL events a vsynced Flip retry produces millions of calls and markers get lost. Results (`work/results/flip-*.txt`):

| `FLIPTEST` test | original | N1a (original Flip) | N1b, original Flip | N1b |
| --- | --- | --- | --- | --- |
| 1 Flip with vsync | 16,453 µs | 16,416 µs | 16,457 µs | 16,463 µs |
| 2 Flip without vsync | 87.6 µs | 88.1 µs | 88.2 µs | 88.2 µs |
| 3 2D frame with vsync | 16,589 µs | 16,437 µs | 16,445 µs | 16,445 µs |
| 4 2D frame without vsync | 2210 µs | 1571 µs (incorrect) | 1832 µs | **1709 µs** |
| 5 Flip without vsync + Lock | 49.1 µs | 20.8 µs | 30.1 µs | 42.3 µs |
| 6 Flip with vsync + GetFlipStatus | 16,437 µs | 16,470 µs | 16,488 µs | 16,491 µs |
| 7 correctness after Flip | 0 bad pixels | 0 | 0 | 0 |

Frame in tests 3 and 4 is fill of entire back buffer and 50 sprite copies. “N1b, original Flip” is current code with `flip` group disabled.

- **2D frame without vsync is 23% shorter than original** (1709 instead of 2210 µs). Gain comes from Blt without waiting for completion, since Flip costs the same in both versions.
- **N1a had a bug (fixed).** With original Flip, our Blt did not know about pending Flip and drew into buffer still on screen. Hence its 1571 µs in test 4. Test 7 did not catch it because it waits for Flip to complete before readback. Blt now waits for change to take effect, including with original Flip.
- **Flip without vsync costs the same in every version** (about 88 µs in full test, 43 µs when test 2 runs alone). Limited by time for chip to accept new display start without sync (`ENGTEST` h: about 94 µs); with one back buffer each Flip waits for previous one (certain).
- **Flip with vsync:** original and our code return `DDERR_WASSTILLDRAWING` while change is pending, so runtime calls Flip about 2 million times in 2 s. CPU spins in runtime rather than HAL. Same in both versions.
- **Original waits for previous change in HAL on Flip without vsync** (300 calls for 300 Flips, average 38 µs), and returns `DDERR_WASSTILLDRAWING` on Flip with vsync (certain from code and events).
- **Frame breakdown in test 4 (N1b, CALL events):**
  - fill of back buffer after Flip: about 11 µs in callback;
  - first sprite copy waits for fill to finish: about 650 µs, about 1 ns per pixel;
  - each next 32×32 copy: 7–8 µs, or 1.8 µs if previous has finished. Chip needs about 8 µs per small blit, most is fixed operation overhead (probable).

  A deeper queue (N2) will free CPU but not shorten chip work.
- **Unchanged:** `DDTEST` as in N1a (Lock 1.9 µs, test 6 157 µs, 0 bad pixels). Full-screen `D3DBENCH` has original times, and all 8 captures are byte-identical to `work/results/shots-orig/` (N1b captures in `work/results/shots-n1b/`). `FLIPTEST` after `D3DBENCH` again has N1b results, so our Flip returns after D3D context destruction.

### Blt with color key (12 Dec 2026)

Our Blt also does SRCCOPY with source and destination keys (`DDBLT_KEYSRCOVERRIDE`, `DDBLT_KEYDESTOVERRIDE`), like original: source key in 0x2130 with bit 0x1000 in 0x2128, destination key in 0x2134 with bit 0x10000, 16-bit value repeated in both halves of register, only low range bound. `DDTEST` got test 9 (200×150 copy with source key), 10 and 11 (readback correctness of both keys: pattern with key-colored pixels every eight along diagonal, shifted rectangles); `FLIPTEST` got test 8 (frame without vsync like test 4, sprites with transparent border).

| Test | N1b (keys in original, MMIO) | our keys |
| --- | --- | --- |
| `DDTEST` 9: 200×150 copy with source key | 232.9 µs | 222.5 µs |
| `DDTEST` 10 and 11: key correctness | 0 bad pixels | 0 bad pixels |
| `FLIPTEST` 8: 2D frame with key, without vsync | 2096 µs | **1665 µs** |
| `FLIPTEST` 4: 2D frame without key, no vsync | 1661 µs | 1699 µs |

- **Transparent sprite frame is 21% shorter.** It costs as much as frame without key because key does not slow chip; original waited for completion on every blit.
- **Original also passes correctness tests.** This confirms register and bit meanings, and that upper key range bound is unnecessary when both bounds are equal (certain).
- **Unchanged:** `DDTEST` 1–8 as in N1a, `D3DBENCH` with original times and captures identical to `shots-orig`, `DDTEST` after `D3DBENCH` again uses our code.

### Video memory write queue (12 Dec 2026)

While looking for original list buffers for N2, I tested the 256 KB area that `.drv` enables with registers 0x2F00–0x2F08 and bit 22 of 0x2C04 when DirectDraw is absent (`docs/03`). It corresponds to the “Command List Control Unit” in the public CyberBlade i1 (VT8601A) datasheet: while engine is busy, register writes enter a ring in video memory and chip executes them in order. On XP the registers are at different addresses than on i1.

**`ENGTEST` q** (`work/results/engtest-q.txt`): programs queue like `.drv` (area at DGROUP:0x2D55, on Tecra 0x180C00 just before first DirectDraw surface), sets bit 22, and writes several operations without waiting for idle.

- Fill 512×256 and three 64×32 fills immediately after: 2.2 µs to submit, work ends after 344 µs, all pixels correct. 50 copies 32×32: 29 µs to submit, ends after 422 µs, pixels correct (certain).
- During work 0x2120 = 0xA4: bit 7 is engine busy, bit 5 clears when queue empties, about 5 µs before last operation ends (probable: bit 5 = something queued). 0x2800 bit 31 sets at end, about 1 µs after bit 7 clears.
- Same run with GR2A bit 0 clear and set, so queue does not need that bit (certain).
- 0x2F00 always reads as 0, even after writing. After mode change with DirectDraw object, initial `.drv` values remain in 0x2F04/0x2F08, so queue must be reprogrammed on every enable (certain).
- Did not test without queue (write during work with bit 22 clear) because it risks a hang. So it is unknown whether writes would also work without queue.

**Our Blt with queue** (`queue` group, `docs/06`): if previous operation is still running, submits next immediately without waiting for idle, with queue work limit about 10 ms. `FLIPTEST` got test 9: frame like test 4 and 1 ms CPU work before Flip without vsync.

| `FLIPTEST`, 640×480, no vsync | original | N1 without queue | with queue |
| --- | --- | --- | --- |
| 4: 2D frame (fill and 50 sprites) | 2202 µs | 1665 µs | **1524–1571 µs** |
| 8: same with keyed sprites | 2083 µs | 1665 µs | **1513 µs** |
| 9: 2D frame + 1 ms CPU work | 3327 µs | 2778 µs | **1663 µs** |
| image correctness after Flip | 0 bad pixels | 0 bad pixels | 0 bad pixels |

- **Blt call takes 1.1–1.2 µs instead of 8–9 µs** because it does not wait for previous operation. CPU work in test 9 is almost entirely hidden behind chip work: frame is twice as short as original.
- **Flip waits for queue to drain**, because buffer coming on screen must be ready: about 0.9 ms per frame. Median frame is 1.08 ms. Occasional long frames happen because NOVSYNC sometimes accepts display start only after 1–1.5 ms instead of about 94 µs; original does the same.
- **`DDTEST`** (`dd-queue.txt`): fill and copy loops as before (150 and 484 µs), because chip limits them. Lock 1.9 µs, all correctness tests have 0 bad pixels.
- Full-screen and windowed **`D3DBENCH`** have original times and all 8 captures are byte-identical to `shots-orig` (`shots-queue`). `DDTEST` after `D3DBENCH` uses queue again.

### Stability loop with GDI (12 Dec 2026)

Criterion from `docs/06`. Each round runs GDISTRES with `DDTEST` (multiplier 3), `FLIPTEST`, windowed `D3DBENCH`, and full-screen `D3DBENCH`; after every run it checks exit codes and all correctness tests. `new` mode, all groups including queue.

- **4 minutes, 5 rounds, 20 runs: all passed** (certain). GDISTRES checked 254k GDI pixels, 0 bad; full-screen worked despite GDISTRES window on top.
- With DirectDraw object, GDI is about 10× slower (1400 iterations in 4 s vs 13,700 in 2 s without DirectDraw), because `.drv` waits for idle chip before every operation (item 7 in `docs/03`).
- GDISTRES window has been stopped at y = 480 since G5 (13 Dec 2026): at y = 516 its bottom went under taskbar and with Quake 3 test reported about 2000 bad pixels even without ICD access to chip (`docs/07`, G5).
- First GDISTRES version reported bad pixels even without DirectDraw: Tecra desktop window obscured part of test window and `GetPixel` returned pixels from that window. Hence foreground window and `WindowFromPoint` check.

### Experiment E1: windowed D3D without drain (12 Dec 2026)

`[new] e1=1` in `HAL.INI` (`docs/06`). Windowed `D3DBENCH`, 640×480:

| Test | without E1 | E1 | full-screen |
| --- | --- | --- | --- |
| 1 clear | 3674 µs | 3537 µs | 1771 µs |
| 4 tris | 7949 µs | **6653 µs** | 4103 µs |
| 5 itris | 6983 µs | **6260 µs** | 4086 µs |
| 6 vb | 9711 µs | **6697 µs** | 4170 µs |
| 8 state | 14926 µs | **13184 µs** | 10799 µs |

- **Image is correct** (certain for these tests): window render buffer captures are byte-identical to `shots-orig`, with and without E1. New `D3DBENCH` check (option `s` in window: compares on-screen window to buffer after test) shows 0 bad pixels in each test. Two GDISTRES runs: 0 bad GDI pixels and unchanged captures.
- **Full-screen unchanged:** times as before and identical captures (full-screen context already has this field set).
- **Remaining difference from full-screen** is Blt 640×480 to screen rather than Flip: about 2.3 ms chip work per frame, counting 256×256 copy in `DDTEST` (probable).

## 3D diagnosis: list capture, `LISTTEST`, `D3DBENCH` variants (13 Dec 2026)

Goal: find where original spends D3D frame time and how much custom `DrawPrimitives2` might gain (N3). Toshiba driver, `new` mode (D3D entirely original), full-screen 640×480×16, Z 16-bit, Flip without vsync, CPU 847 MHz.

**D1: original command list capture** (`hal-new --capture 512`, `CAPDUMP`, `capdec.py`; `work/results/cap-d3d.bin`, `cap-d2.bin`). All words from `D3DBENCH` run decode to known packets, no unknown words. Packet format and how original encodes triangles, strips, Clear, and texture changes are described in `docs/03` (“Command list packet format”).

**D3: `LISTTEST`** (`work/results/listtest-1.txt`, 3 MB AGP buffer borrowed from original ring):

| List | Time |
| --- | --- |
| 16 NOPs (start overhead only) | 7.1 µs |
| NOP, from 16K words | 23 ns per word (about 174 MB/s) |
| 3D register write 0x2D94, fixed or variable value | 46 ns per packet (2 words) |
| 2D register write 0x2130 | 46 ns per packet |
| sequence of 16 words to 0x2CC0 | 397 ns (17 words) |

Chip executes register writes at list fetch rate: packet costs only its length, 23 ns per word (certain for these registers). One list adds about 7 µs overhead.

**D2: `D3DBENCH` variants** (frame time; Clear in every frame 1.84 ms; `work/results/d3d-d2-2.txt`, `d3d-tex-3.txt`, `d3d-base-fs2.txt`, `d3d-mip.txt`):

| Test | Frame | Per triangle, subtracting Clear |
| --- | --- | --- |
| 4 tris: 2000 triangles, 10×10 px, untextured | 4205 µs | 1.18 µs |
| 9 tiny: same, 2×2 px | 2765–3143 µs | 0.46–0.68 µs |
| 10 big: same, 30×30 px | 11,104 µs | 4.6 µs (about 97 Mpix/s with Z) |
| 11 strip: 10×10 cells in strips (6 words per triangle instead of 16) | 4193 µs | 1.18 µs |
| 12 tex1: 500 × 2 triangles 10×10 with full 256×256 texture, no texture change | 10,014 µs | 8.2 µs |
| 13 same: like tex1, `SetTexture` same texture per batch | 10,025 µs | 8.2 µs |
| 8 state: like tex1, change texture each batch | 11,125 µs | 9.3 µs (+2.2 µs per change) |
| 14 stex1: like tex1, 8×8 texture | 3330 µs | 1.5 µs |
| 15 stex: like stex1, change each batch | 4164 µs | 2.3 µs (+1.7 µs per change) |
| 19 mip: like tex1, texture with 9 mip levels | 3213 µs | 1.4 µs |
| 18 nolock: textured rectangle and 2000 untextured triangles | 7950–8358 µs | – |
| 7 texlock: same with Lock on rectangle's texture | 8676–8759 µs | – |
| 17 texfree: same with Lock on unused texture | 8450–8538 µs | – |
| 16 bblock: tris and back buffer Lock after scene | 5535–5601 µs | – |

Findings (certain for these scenes):

- **Triangles cost as much as chip work.** Small untextured triangle takes 0.46–0.68 µs (run-to-run spread), 50 px takes 1.18 µs, then about 97 Mpix/s with Z buffer. Strips (6 words per triangle instead of 16) and indices do not change 10×10 triangle time, so list data volume is not limiting them. For the smallest triangles, fetching 16 words (0.37 µs) is most of their time, so shorter encoding may help there (check with small triangle strip test).
- **Texture change costs 1.7–2.2 µs**, of which about 0.7 µs is state packets (about 15 register writes and sequence to 0x2D50). `SetTexture` of same texture costs nothing (runtime or original skips it).
- **Most expensive are large textures reduced without mipmaps:** 10×10 triangle with full 256×256 texture costs about 8 µs; with mipmaps 1.4 µs, same as with 8×8 texture. Original reports mipmaps (`TextureFilterCaps` 0x1F03073F) and chip supports them, so this is app choice, not driver loss. Original also reports textures in AGP: 20 MB alongside 15 MB local.
- **D3D Lock costs 0.2–0.8 ms per frame** (texlock and texfree vs nolock): Lock drains queue, so CPU and chip stop working in parallel. Locking unused texture costs as much as used one. Back buffer Lock adds 1.3 ms, but waiting for rendering to finish there is necessary.
- **E2 experiment** (texture Lock with D3D: drain lists with original functions, without waiting for 0x2120 bit 2): texlock, texfree, and nolock times unchanged (8759, 8450, 7977 µs), captures identical to original. Waiting for display-start change in Lock costs nothing; E2 code removed.
- **CPU in `DrawPrimitives2`:** 18.5 µs per call with 100 triangles (0.19 µs per triangle), about 15% of time those triangles take on chip.

**Where full-screen D3D frame time goes:** almost all in chip (fill, Z, textures, triangle setup). Original queues up to 4 frames, does not wait in `DrawPrimitives2` or Clear, and submits only changed registers. Custom `DrawPrimitives2` can mainly reduce CPU cost (0.19 µs per triangle) and some texture change overhead; it cannot increase chip throughput. Implications for stages: `docs/06`.

After removing E2 code, HAL redeployed: `D3DBENCH` times as above (`work/results/d3d-final.txt`), captures of tests 1–6 and 8 identical to original (`shots-orig`).

## Changing driver

Tecra has Toshiba driver 6.50.6046-003.22 from `t820vid8.exe`, same as described in `docs/03` (since 12 Dec 2026).

- **Backup of previous (6.50.6077):** `C:\TRIDTEST\BAK6077` on Tecra and `work/tecra/bak6077/` on Mac (ignored), with `MANIFEST.txt` (SHA-256). Contains files from its INF `CopyFiles` lists, INF itself (`TRIDDTIC.INF`), and registry exports: `Display` class, `Enum\PCI`, `OpenGLdrivers`, `VxD`, Trident keys, `Run`, and full registry (`FULL.REG`). `TRID9910.DLL` in backup is original, not proxy.
- **Install (manually, on Tecra):** package contents without `install.exe` and `Dcat.bat` uploaded by agent to `C:\TRIDTEST\T820VID8` (files `*._` remain compressed; Windows installer expands them). Then Display → Settings → Advanced → Adapter → Change → “Display a list of all drivers…” → Have Disk → `C:\TRIDTEST\T820VID8` → “Trident CyberBlade XP (22)”; on version conflict answer “No” (6077 files are newer); reboot.
- **After installation:** all 21 driver files in `SYSTEM` match package, and `Display\0001` is “Trident CyberBlade XP (22)”, `Ver` 6.50.6046-003.22, `MatchingDeviceId` `PCI\VEN_1023&DEV_9910&SUBSYS_00011179` (certain). Toshiba INF does not delete previous driver's `OpenGLdrivers\trid9910` → `tridicdf.dll` entry; removed whole key using `regedit /s` and file containing `[-HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\OpenGLdrivers]` (`regedit` in Win98 supports key deletion, checked by export). `TRIDICDF.DLL` itself remains in `SYSTEM`, unregistered. Then `setup-orig` without `--force`.
- **Name in Windows (since v0.2.0):** `SETUP.EXE` writes “Seler Driver v0.2.0 for Cyberblade XP”, with its own version number, to `DriverDesc` in the `Display\0001` key and to `DeviceDesc` in `Enum\PCI\VEN_1023&DEV_9910…`. Windows shows it at once, without a restart. Toshiba's name is kept as `SelerOldDesc` in the class key and comes back after `SETUP.EXE /u`. No file of the Toshiba driver reads these entries (certain: strings of the package files searched, tested on the Tecra).
- **Proxy on Toshiba driver:** `deploy-hal`, then `dxdiag /t`. `DriverInit` again arrived twice, context `0x035F:0x652A`, returned `0x80310750`. G structure is therefore at DGROUP offset 0x652A, as `docs/03` describes (certain). Modules in `DDHELP.EXE` as before.
- **Return to 6077:** same wizard from `C:\TRIDTEST\BAK6077` (INF `TRIDDTIC.INF` matches `SUBSYS_99101023`, so probably select model manually), then `regedit /s` with `OPENGL.REG` from backup and `setup-orig --force`.

## First session: remaining questions

Agent and proxy logs will answer:

- whether `DriverInit` is called once at system startup or on every mode change (it arrived twice on first DirectDraw use, in same `DDHELP.EXE` process; mode change not checked). If latter, can switch `orig`/`measure`/`new` without reboot, only resolution change;
- whether anything loads HAL before agent;
- ~~whether DirectX runtime holds Win16Mutex during callbacks~~: resolved 13 Dec 2026, differently from plan: proxy asks kernel32 (`_ConfirmWin16Lock`, `hal/w16lock.h`) at entry of every callback whether thread holds lock; `stats` shows this in W16 column. Result: yes, in all engine callbacks (`docs/06`);
- whether agent stays alive while app hangs in HAL;
- actual reboot duration.

## One-time Tecra setup (manual)

1. **Backup.** Best is whole disk image. Minimum: copy `C:\WINDOWS\SYSTEM\TRID9910.*` and registry (`scanreg /backup`).
2. **Network.** NIC driver, TCP/IP, and **static address** entered in Windows (not DHCP), outside router DHCP pool or reserved in router. With DHCP Tecra gets lease about 2 minutes after startup, so reboot took 160 s (measured). Mac also needs static address.
3. **Logon without window.** “Windows Logon” as primary with blank password, or automatic logon through TweakUI.
4. **`MSDOS.SYS`.** First `attrib -r -s -h C:\MSDOS.SYS`, then add `AutoScan=0`, `BootDelay=0`, `Logo=0` in `[Options]` section.
5. **Power.** AC supply, fixed full CPU speed, screen saver and sleep disabled.
6. **Record** DirectX version (dxdiag), panel resolution, and free disk space.
7. **Initial agent upload.** On Mac run `tecractl.py init --mac-ip <Mac address> --agent-ip <Tecra address>`, then `tecractl.py serve-agent`. Script writes Mac address and token to agent file and serves it over HTTP. On Tecra, open `http://<Mac address>:8000/` in Internet Explorer, save `TAGENT.EXE`, double-click it. Agent copies itself to `C:\TRIDTEST`, writes `AGENT.INI`, adds itself to startup (`HKLM\...\Run`, value `TridAgent`), and connects to Mac. `TAGENT.EXE --uninstall` removes it from startup. After that all is remote: `tecractl.py info`, then once `tecractl.py setup-orig`.
8. **macOS firewall.** Allow Python incoming connections on agent port (TCP) and event port (UDP).

## Security

- Agent connects only to Mac address in its config and accepts commands only from it. Connection is not encrypted, so neither Tecra nor Mac ports should be exposed to internet.
- Results go to ignored `work/results/`: timings, captures, and command lists captured from original. Command lists are data from Trident driver operation, so do not publish them.

## Work order

1. **Agent and `tecractl.py`** (done: `tools/tecra/`; script checked with mock, agent not yet on real Windows 98). Agent can be checked without Tecra in “p2 400” machine in 86Box: RTL8139C+ NIC with SLiRP network, so Mac is 10.0.2.2 and incoming connections appear from 127.0.0.1. Separate config: `TECRA_CONF=work/tecra-vm.ini tecractl.py init --mac-ip 10.0.2.2`, then `serve-agent` and install as on Tecra (check whether Windows in this machine has NIC driver).
2. **Proxy.** Modes, shared memory event ring, callback timing.
3. **`d3dbench`** (done: `tools/tecra/bench/d3dbench.c`, first results below). Logic can also be checked in 86Box (Voodoo3); performance only on Tecra.
4. **First Tecra session.** Setup from list above, answer questions in previous section, baseline original measurements.
