#!/bin/sh
# deploy.sh       świeże biblioteki Glide tam, skąd bierze je Windows na Tecrze: SYSTEM\SELER
#
# Gdy biblioteki są zainstalowane (SETUP.EXE), klucz KnownDLLs omija kopie w katalogach gier, więc
# game.sh, ofgl.sh i rules.sh wgrywają je tym skryptem. Bez instalacji dopisuje też klucz (glide.reg).
cd "$(dirname "$0")/../.." || exit 1
t() { python3 -I tools/tecra/tecractl.py --agent-timeout 60 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
d='C:\WINDOWS\SYSTEM\SELER'
all() {
    for l in glide2x glide3x glide; do
        t put glide/build/$l.dll "$d\\$(echo $l | tr a-z A-Z).DLL" | grep '^PUT' || return 1
    done
}
if all; then exit 0; fi
t mkdir "$d"; t put glide/glide.reg 'C:\TRIDTEST\GLIDE.REG'
t run --timeout 20 'C:\WINDOWS\REGEDIT.EXE /s C:\TRIDTEST\GLIDE.REG'
all
