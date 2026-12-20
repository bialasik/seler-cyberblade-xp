#!/bin/sh
# glxrun.sh NAZWA [ROZDZIELCZOŚĆ] [SCENY]
#
# GLExcess 1.2v (Paolo Martella, www.glexcess.com, instalator glxsv12v.exe) w C:\GLEXCESS na
# Tecrze: tryb benchmarku (wbudowany XSMark) z linii poleceń, pełny ekran, domyślnie 640x480@16
# i wszystkie 12 scen (ok. 7,5 min). -d 0: program kończy się bez okna wyników. Wynik dopisuje
# do RESULTS.HTM (min/śr/maks fps na scenę, suma XSMarks) i RESULTS.TXT (system, tryb).
# Pliki: work/results/glx/NAZWA.htm i NAZWA.txt; wypisuje XSMarks i średnie fps scen.
cd "$(dirname "$0")/../../.." || exit 1
name=$1; res=${2:-640x480@16}; sc=${3:-1,2,3,4,5,6,7,8,9,10,11,12}
out=work/results/glx; mkdir -p $out
T() { python3 -I tools/tecra/tecractl.py --agent-timeout 1000 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
T run --timeout 900 --cwd 'C:\GLEXCESS' 'C:\GLEXCESS\GLXSV1~1.EXE' -b -r "$res" -f 1 -g 128 -s "$sc" -d 0 \
  -n "$name" | grep '^RUN' | sed 's/.*: kod/  kod/'
T get 'C:\GLEXCESS\RESULTS.HTM' $out/$name.htm >/dev/null
T get 'C:\GLEXCESS\RESULTS.TXT' $out/$name.txt >/dev/null
python3 -I - $out/$name.htm "$name" <<'PY'
import re, sys, html
s = html.unescape(re.sub(r"<[^>]+>", " ", open(sys.argv[1], encoding="latin-1").read()))
s = re.sub(r"\s+", " ", s)
i = s.rfind(sys.argv[2] + " ")
m = re.search(r"(\d+) - XSMARKS.*?AVG ((?:\d+ )+)", s[i:])
print("%-14s %s XSMarks, średnie fps scen: %s" % (sys.argv[2], m.group(1), m.group(2).strip()) if m else "brak wyniku")
PY
