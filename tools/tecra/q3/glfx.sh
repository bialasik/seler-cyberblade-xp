#!/bin/sh
# glfx.sh NAZWA "linie INI" : GLBENCH x (funkcje przeniesione z swrast do układu: nożyczki,
# maska koloru, linie i punkty, glPolygonMode, mgła i kolor zwierciadlany, szablon, Clear Z
# 24 bit), zrzuty GLB220-226, czasy linii i punktów, liczniki z logu ICD. Wzorzec to ten sam
# test przy rysowaniu programowym:
#   tools/tecra/q3/glfx.sh sw "tri=0"; tools/tecra/q3/glfx.sh hw ""
#   python3 -I tools/tecra/q3/bmpdiff.py work/results/glfx/sw work/results/glfx/hw 220 221 222 223 224 225 226
# Trzeci argument c: GLBENCH c (GL_COMBINE, ramka tekstury, palety), zrzuty GLB230-232;
# v: sprite'y (W2.1), GLB240-243; n: tło Z=1 (W3.1, bgdefer), GLB250-256; e: pas ochronny
# (W4.1, guard), GLB260-263.
d=$(dirname "$0")
"$d/glini.sh" "$2" >/dev/null
cd "$d/../../.." || exit 1
D=work/results/glfx/$1; mkdir -p $D
T() { python3 -I tools/tecra/tecractl.py --agent-timeout 60 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
OPT=${3:-x}
case "$OPT" in
c) SHOTS="230 231 232";;
v) SHOTS="240 241 242 243";;
n) SHOTS="250 251 252 253 254 255 256";;
e) SHOTS="260 261 262 263";;
*) SHOTS="220 221 222 223 224 225 226 227 228";;
esac
T run --timeout 300 'C:\TRIDTEST\GLBENCH.EXE' 'C:\TRIDTEST\GLBENCH.TXT' $OPT | tail -1
T get 'C:\TRIDTEST\GLBENCH.TXT' $D/glbench.txt >/dev/null
for i in $SHOTS; do T get "C:\\TRIDTEST\\GLB$i.BMP" $D/glb$i.bmp >/dev/null; done
T get 'C:\TRIDTEST\TRIDGL.LOG' $D/tridgl.log >/dev/null
grep -a "format\|linie:\|punkty:\|sprites:\|sky:\|guard:\|BLAD\|brak" $D/glbench.txt | tr -d '\r'
awk '{l[NR]=$0} /start: tridgl/{p=NR} END{for(i=p;i<=NR;i++) print l[i]}' $D/tridgl.log \
    | grep -a "hwtri: \(linii\|swrast\|układ\|trójkątów\|bgdefer\|guard\)\|limit" | sort | uniq -c | cut -c1-200
