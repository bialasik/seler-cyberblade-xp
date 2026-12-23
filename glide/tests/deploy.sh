#!/bin/sh
# deploy.sh       świeża glide2x.dll tam, skąd bierze ją Windows na Tecrze: SYSTEM\SELER
#
# Gdy biblioteka jest zainstalowana (SETUP.EXE), klucz KnownDLLs omija kopie w katalogach gier, więc
# game.sh, ofgl.sh i rules.sh wgrywają ją tym skryptem. Bez instalacji dopisuje też klucz (glide.reg).
cd "$(dirname "$0")/../.." || exit 1
t() { python3 -I tools/tecra/tecractl.py --agent-timeout 60 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
d='C:\WINDOWS\SYSTEM\SELER'
if t put glide/build/glide2x.dll "$d\\GLIDE2X.DLL" | grep '^PUT'; then exit 0; fi
t mkdir "$d"; t put glide/glide.reg 'C:\TRIDTEST\GLIDE.REG'
t run --timeout 20 'C:\WINDOWS\REGEDIT.EXE /s C:\TRIDTEST\GLIDE.REG'
t put glide/build/glide2x.dll "$d\\GLIDE2X.DLL" | grep '^PUT'
