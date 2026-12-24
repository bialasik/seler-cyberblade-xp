#!/bin/sh
# hlrun.sh NAZWA DEMO [argumenty silnika ...]
#
# Half-Life: Uplink (C:\HLDEMO) na Tecrze: timedemo DEMO (valve\DEMO.dem, nagrane w grze komendą
# record) przez OpenGL w pełnym ekranie 640x480x16. Silnik i tryb gra bierze z rejestru
# (HKCU\Software\Valve\HLDemo\Settings: EngineType 2 = OpenGL, EngineMode 3 = 640x480),
# skrypt wgrywa je z tools/tecra/hl/hlgl.reg przed każdym przebiegiem. Wynik timedemo trafia do
# valve\qconsole.log (-condebug dopisuje, więc log jest usuwany przed startem); LOGWAIT.EXE
# wpisuje po nim quit. Dalsze argumenty idą do gry bez zmian, np. +gl_texturemode GL_NEAREST.
# Wyniki: work/results/hl/NAZWA.qcon (konsola gry) i NAZWA.tridgl (log ICD).
cd "$(dirname "$0")/../../.." || exit 1
. tools/tecra/logon.sh
name=$1; demo=$2; shift 2
out=work/results/hl; mkdir -p $out
T() { python3 -I tools/tecra/tecractl.py --agent-timeout 120 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
T put tools/tecra/hl/hlgl.reg 'C:\TRIDTEST\HLGL.REG' >/dev/null
T run --timeout 30 'C:\WINDOWS\REGEDIT.EXE' /s 'C:\TRIDTEST\HLGL.REG' >/dev/null
T rm 'C:\HLDEMO\VALVE\QCONSOLE.LOG' >/dev/null
T rm 'C:\TRIDTEST\TRIDGL.LOG' >/dev/null
# shellcheck disable=SC2086
T run --timeout 420 --cwd 'C:\HLDEMO' 'C:\TRIDTEST\LOGWAIT.EXE' 400 'C:\HLDEMO\VALVE\QCONSOLE.LOG' \
  seconds 'C:\HLDEMO\HLDEMO.EXE' -console -condebug "$@" +timedemo "$demo" | sed 's/^/  /' | grep -v '^  $'
T get 'C:\HLDEMO\VALVE\QCONSOLE.LOG' $out/$name.qcon >/dev/null
T get 'C:\TRIDTEST\TRIDGL.LOG' $out/$name.tridgl >/dev/null
printf '%-14s %s\n' "$name" "$(tr '\r' '\n' < $out/$name.qcon | grep -a 'seconds' | tail -1)"
