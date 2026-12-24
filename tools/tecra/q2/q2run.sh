#!/bin/sh
# q2run.sh NAZWA [cvar wartość ...]
#
# Quake 2 Demo 3.14 na Tecrze (C:\Q2DEMO): timedemo demos/q2demo1.dm2 przez renderer OpenGL
# (domyślnie okno 640x480). Pary cvar wartość nadpisują ustawienia, np.:
# q2run.sh f800 vid_fullscreen 1 gl_mode 4
# Każda para to DWA osobne argumenty. Gra zapisuje cvary w config.cfg, więc skrypt zawsze
# ustawia gl_ext_multitexture 1 (para w argumentach nadpisuje). Po demie gra zostaje w konsoli (komendy po map są
# odkładane do wejścia klienta do gry, a przy demie go nie ma), więc LOGWAIT.EXE czeka na
# wynik w QCONSOLE.LOG (logfile 2: zapis na bieżąco) i wpisuje do gry quit.
# Wyniki: work/results/q2/NAZWA.qcon (konsola gry) i NAZWA.tridgl (log ICD).
cd "$(dirname "$0")/../../.." || exit 1
. tools/tecra/logon.sh
name=$1; shift
out=work/results/q2; mkdir -p $out
args=""
while [ $# -ge 2 ]; do args="$args +set $1 $2"; shift 2; done
T() { python3 -I tools/tecra/tecractl.py --agent-timeout 120 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
T rm 'C:\Q2DEMO\BASEQ2\QCONSOLE.LOG' >/dev/null
T rm 'C:\TRIDTEST\TRIDGL.LOG' >/dev/null
# shellcheck disable=SC2086
T run --timeout 420 --cwd 'C:\Q2DEMO' 'C:\TRIDTEST\LOGWAIT.EXE' 400 'C:\Q2DEMO\BASEQ2\QCONSOLE.LOG' \
  seconds: 'C:\Q2DEMO\QUAKE2.EXE' +set vid_ref gl +set gl_mode 3 +set vid_fullscreen 0 \
  +set logfile 2 +set gl_ext_multitexture 1 $args +set timedemo 1 +map q2demo1.dm2 | sed 's/^/  /' | grep -v '^  $'
T get 'C:\Q2DEMO\BASEQ2\QCONSOLE.LOG' $out/$name.qcon >/dev/null
T get 'C:\TRIDTEST\TRIDGL.LOG' $out/$name.tridgl >/dev/null
printf '%-14s %s\n' "$name" "$(grep -ao '[0-9]* frames, [0-9.]* seconds: [0-9.]* fps' $out/$name.qcon | tail -1)"
