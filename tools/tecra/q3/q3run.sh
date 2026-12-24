#!/bin/sh
# q3run.sh NAZWA [cvar wartość ...]
#
# Quake 3 Demo na Tecrze: timedemo demo001 (domyślnie okno 640x480, r_picmip 1,
# GL_LINEAR_MIPMAP_NEAREST, światła dynamiczne włączone). Pary cvar wartość nadpisują
# ustawienia, np.: q3run.sh x1024 r_fullscreen 1 r_mode 6
# Każda para to DWA osobne argumenty (w zsh nie podawać "r_mode 6" w jednej zmiennej).
# Wyniki: work/results/q3/NAZWA.qcon (konsola gry) i NAZWA.tridgl (log ICD).
cd "$(dirname "$0")/../../.." || exit 1
. tools/tecra/logon.sh
name=$1; shift
out=work/results/q3; mkdir -p $out
args=""
while [ $# -ge 2 ]; do args="$args +set $1 $2"; shift 2; done
T() { python3 -I tools/tecra/tecractl.py --agent-timeout 120 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
# shellcheck disable=SC2086
T run --timeout 400 --cwd 'C:\Q3ADEMO' 'C:\Q3ADEMO\QUAKE3.EXE' +set r_fullscreen 0 +set r_mode 3 \
  +set logfile 2 +set r_picmip 1 +set r_textureMode GL_LINEAR_MIPMAP_NEAREST +set r_vertexLight 0 \
  +set r_dynamiclight 1 $args +set nextdemo quit +timedemo 1 +demo demo001 >/dev/null
T get 'C:\Q3ADEMO\DEMOQ3\QCONSOLE.LOG' $out/$name.qcon >/dev/null
T get 'C:\TRIDTEST\TRIDGL.LOG' $out/$name.tridgl >/dev/null
printf '%-14s %s\n' "$name" "$(grep -a 'frames.*seconds.*fps' $out/$name.qcon | tail -1 | tr -d '\r')"
