Seler Driver for Trident CyberBlade XP @VERSION@
================================================

A faster Windows 98 driver for the Trident CyberBlade XP in the Toshiba Tecra 8200:
hardware OpenGL (the original driver has software OpenGL only), Glide for games
written for 3dfx Voodoo cards, and faster DirectDraw/Direct3D.
Source code: https://github.com/bialasik/seler-cyberblade-xp

Files
-----
SETUP.EXE     installer (SETUP.EXE /u removes Seler Driver)
T820VID8.EXE  original Toshiba Trident display driver 6.50.6046 for the Tecra 8200
TRID9910.DLL  DirectDraw/Direct3D HAL proxy; loads the original HAL as TRI9910O.DLL
TRIDGL.DLL    hardware OpenGL driver (ICD) built on Mesa 7.8.2
GLIDE2X.DLL   Glide 2.x library; games see a Voodoo 3
GLIDE3X.DLL   the same for games that use Glide 3.x
GLIDE.DLL     the same for the oldest games (Glide 2.1)
DOS\          GLIDE2X.OVL, Glide for DOS games; you copy it to a game yourself (see below)
TRIDCFG.DLL   "3D Driver" and "Glide" pages in Display Properties > Settings > Advanced
MANUAL\       registry files and HAL.INI for a manual installation
SHA256.TXT    SHA-256 checksums of the program files

Installation
------------
1. Extract all files to one folder. Keep the folder until installation finishes.
2. Run SETUP.EXE.
   - If the Toshiba driver is not installed yet, SETUP.EXE starts T820VID8.EXE. Finish the
     Toshiba installer and restart Windows; Seler Driver setup then continues by itself.
   - Otherwise SETUP.EXE installs Seler Driver right away.
3. Restart Windows when asked.

SETUP.EXE keeps the original HAL as C:\WINDOWS\SYSTEM\TRI9910O.DLL, replaces TRID9910.DLL
at the next start, copies TRIDGL.DLL and TRIDCFG.DLL, creates C:\TRIDTEST\HAL.INI
(mode=new) and registers the OpenGL driver and the pages. Windows then shows the display
adapter as "Seler Driver @VERSION@ for Cyberblade XP". The three Glide libraries go to
C:\WINDOWS\SYSTEM and to its SELER folder. The KnownDLLs registry key makes Windows load
them from SELER, so a glide2x.dll that comes with a game is not used.

Settings: the "3D Driver" and "Glide" pages, or C:\TRIDTEST\TRIDGL.INI ([gl] section),
C:\TRIDTEST\HAL.INI and C:\TRIDTEST\GLIDE.INI.

Removing: run SETUP.EXE /u and restart Windows. The original Toshiba driver comes back with
its name, and so do Glide libraries that were in C:\WINDOWS\SYSTEM before.

Glide games
-----------
Games made only for 3dfx cards find a Voodoo 3 and need no setup. Games that can also use
OpenGL or Direct3D see no 3dfx card, so they pick those. To give such a game Glide, start it
once, then open the "Glide" page, select the game and choose "Show Glide".
If a game stops finding a 3dfx card after another game was installed, that game probably
replaced a Glide library in C:\WINDOWS\SYSTEM. Press "Repair library" on the "Glide" page.

DOS games for 3dfx cards
------------------------
This works for games that keep Glide in a separate file named GLIDE2X.OVL. Games that have
Glide built into the program do not work.
1. In the game's folder rename its own GLIDE2X.OVL, for example to GLIDE2X.OLD, and copy
   DOS\GLIDE2X.OVL there.
2. Start the game from Windows. It takes the whole screen. Leave it through its own menu:
   Windows 98 cannot switch away from such games, so Alt+Tab does not work.
3. MS-DOS mode works too, without EMM386. The mouse and sound then need their own DOS
   drivers. A CPU without SSE (Pentium II, Celeron up to 533 MHz) needs MS-DOS mode.
After an upgrade copy the new GLIDE2X.OVL to each DOS game again: setup does not do it.
Tested with the 3dfx demos of Archimedean Dynasty, Extreme Assault and Grand Theft Auto.
If Archimedean Dynasty stops on a dark screen between the menu and a mission, press
Num Lock: the game is waiting for an answer from the keyboard that got lost.

License
-------
T820VID8.EXE remains copyright Trident Microsystems and Toshiba. The Seler Driver
MIT license excludes this file.

Seler Driver: MIT license (LICENSE.TXT). OpenGL core: Mesa 7.8.2, MIT license,
(c) Brian Paul and others. Parts of the Glide libraries: RetroGPU, MIT license, (c) The
Nulph (RETROGPU.TXT). Trident, CyberBlade, Toshiba, Tecra, 3dfx, Voodoo and Glide are trademarks
of their owners; this project is not affiliated with them. No warranty: back up your system
first.
