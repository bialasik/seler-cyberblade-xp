#!/bin/sh
# glbz.sh NAZWA "linie INI" [opcje GLBENCH, domyślnie z]
#
# GLBENCH z ze zrzutami GLB1-9.BMP i porównanie piksel po pikselu ze wzorcem
# work/results/g4b/vr1 (zrzuty z G4, poza repozytorium; gdy go brak, zrobić wzorzec tym
# skryptem na sprawdzonej wersji i skopiować do tego katalogu). Wypisuje liczbę różnych
# pikseli w każdym z 9 obrazów: oczekiwane same zera.
d=$(dirname "$0")
"$d/glini.sh" "$2" >/dev/null
cd "$d/../../.." || exit 1
D=work/results/glbz/$1; mkdir -p $D
T() { python3 -I tools/tecra/tecractl.py --agent-timeout 60 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
T run --timeout 300 'C:\TRIDTEST\GLBENCH.EXE' 'C:\TRIDTEST\GLBENCH.TXT' "${3:-z}" | tail -1
T get 'C:\TRIDTEST\GLBENCH.TXT' $D/glbench.txt >/dev/null
for i in 1 2 3 4 5 6 7 8 9; do T get "C:\\TRIDTEST\\GLB$i.BMP" $D/glb$i.bmp >/dev/null; done
python3 -I tools/tecra/q3/bmpdiff.py work/results/g4b/vr1 $D 1 2 3 4 5 6 7 8 9
