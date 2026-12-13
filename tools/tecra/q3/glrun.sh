#!/bin/sh
# glrun.sh NAZWA "linie INI rozdzielone ;" [cvar wartość ...]
#
# Ustawia TRIDGL.INI (glini.sh), uruchamia q3run.sh i wypisuje z logu ICD profil klatki.
# Przykład: glrun.sh x1024-sq1 "sqclip=1" r_fullscreen 1 r_mode 6
# Po serii pomiarów przywrócić INI: tools/tecra/q3/glini.sh
d=$(dirname "$0")
name=$1; ini=$2; shift 2
"$d/glini.sh" "$ini" >/dev/null
"$d/q3run.sh" "$name" "$@"
cd "$d/../../.." || exit 1
awk '{l[NR]=$0} /start: tridgl/{p=NR} END{for(i=p;i<=NR;i++) print l[i]}' work/results/q3/$name.tridgl \
  | grep -E "prof: (klat|  (flush|kickwait|xferwait))" | cut -c10-
