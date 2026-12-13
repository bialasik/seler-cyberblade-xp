#!/bin/sh
# gldl.sh NAZWA "linie INI" : GLBENCH l (światła dynamiczne, sqclip), zrzuty GLB210-212,
# czasy klatki i liczniki sqclip z logu ICD. Porównanie dwóch przebiegów:
#   python3 -I tools/tecra/q3/bmpdiff.py work/results/gldl/A work/results/gldl/B 210 211 212
d=$(dirname "$0")
"$d/glini.sh" "$2" >/dev/null
cd "$d/../../.." || exit 1
D=work/results/gldl/$1; mkdir -p $D
T() { python3 -I tools/tecra/tecractl.py --agent-timeout 60 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
T run --timeout 300 'C:\TRIDTEST\GLBENCH.EXE' 'C:\TRIDTEST\GLBENCH.TXT' l | tail -1
T get 'C:\TRIDTEST\GLBENCH.TXT' $D/glbench.txt >/dev/null
for i in 210 211 212; do T get "C:\\TRIDTEST\\GLB$i.BMP" $D/glb$i.bmp >/dev/null; done
T get 'C:\TRIDTEST\TRIDGL.LOG' $D/tridgl.log >/dev/null
grep -a "dlight" $D/glbench.txt | tr -d '\r'
awk '{l[NR]=$0} /start: tridgl/{p=NR} END{for(i=p;i<=NR;i++) print l[i]}' $D/tridgl.log | grep -a "sqclip:\|limit" | cut -c10-
