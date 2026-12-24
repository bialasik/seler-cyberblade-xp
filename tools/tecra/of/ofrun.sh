#!/bin/sh
# ofrun.sh NAZWA [DEMO [argumenty silnika ...]]
#
# Half-Life: Opposing Force Demo (paczka „Opposing Force with BLAST” z archive.org, C:\OFDEMO)
# na Tecrze: timedemo DEMO (domyślnie blast, gearbox\blast.dem) przez OpenGL w pełnym ekranie
# 640x480 (-opengl -width -height -full). Wynik timedemo trafia do gearbox\qconsole.log
# (-condebug dopisuje, więc log jest usuwany przed startem); LOGWAIT.EXE wpisuje po nim quit.
# Dalsze argumenty idą do gry po +timedemo, np. +toggleconsole albo -width 1024 -height 768.
# LIMIT=N skraca najdłuższy przebieg (domyślnie 600 s).
# Wyniki: work/results/of/NAZWA.qcon (konsola gry) i NAZWA.tridgl (log ICD).
cd "$(dirname "$0")/../../.." || exit 1
. tools/tecra/logon.sh
name=$1; demo=${2:-blast}; [ $# -ge 2 ] && shift 2 || shift $#
limit=${LIMIT:-600}; out=work/results/of; mkdir -p $out
T() { python3 -I tools/tecra/tecractl.py --agent-timeout 120 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
T rm 'C:\OFDEMO\GEARBOX\QCONSOLE.LOG' >/dev/null
T rm 'C:\TRIDTEST\TRIDGL.LOG' >/dev/null
# shellcheck disable=SC2086
T run --timeout $((limit + 20)) --cwd 'C:\OFDEMO' 'C:\TRIDTEST\LOGWAIT.EXE' -click Console "$limit" 'C:\OFDEMO\GEARBOX\QCONSOLE.LOG' \
  seconds 'C:\OFDEMO\OFDEMO.EXE' -game gearbox -dev -opengl -width 640 -height 480 -full -console -condebug \
  +timedemo "$demo" "$@" | sed 's/^/  /' | grep -v '^  $'
T get 'C:\OFDEMO\GEARBOX\QCONSOLE.LOG' $out/$name.qcon >/dev/null
T get 'C:\TRIDTEST\TRIDGL.LOG' $out/$name.tridgl >/dev/null
printf '%-14s %s\n' "$name" "$(tr '\r' '\n' < $out/$name.qcon | grep -a 'seconds' | tail -1)"
