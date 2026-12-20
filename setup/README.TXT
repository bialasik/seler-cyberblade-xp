Seler Driver for Trident CyberBlade XP @VERSION@
================================================

A faster Windows 98 driver for the Trident CyberBlade XP in the Toshiba Tecra 8200:
hardware OpenGL (the original driver has software OpenGL only) and faster
DirectDraw/Direct3D. Source code: https://github.com/bialasik/seler-cyberblade-xp

Files
-----
SETUP.EXE     installer (SETUP.EXE /u removes Seler Driver)
T820VID8.EXE  original Toshiba Trident display driver 6.50.6046 for the Tecra 8200
TRID9910.DLL  DirectDraw/Direct3D HAL proxy; loads the original HAL as TRI9910O.DLL
TRIDGL.DLL    hardware OpenGL driver (ICD) built on Mesa 7.8.2
TRIDCFG.DLL   "3D Driver" tab in Display Properties > Settings > Advanced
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
(mode=new) and registers the OpenGL driver and the tab.

Settings: the "3D Driver" tab, or C:\TRIDTEST\TRIDGL.INI ([gl] section) and
C:\TRIDTEST\HAL.INI.

Removing: run SETUP.EXE /u and restart Windows. The original Toshiba driver comes back.

License
-------
T820VID8.EXE remains copyright Trident Microsystems and Toshiba. The Seler Driver
MIT license excludes this file.

Seler Driver: MIT license (LICENSE.TXT). OpenGL core: Mesa 7.8.2, MIT license,
(c) Brian Paul and others. Trident, CyberBlade, Toshiba and Tecra are trademarks of their
owners; this project is not affiliated with them. No warranty: back up your system first.
