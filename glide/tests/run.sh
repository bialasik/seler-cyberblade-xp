#!/bin/sh
# Testy zgodności Glide na Tecrze: CONFORM.EXE z listą testów w jednym uruchomieniu, wyniki
# w work/results/glide/NAZWA, porównanie ze wzorcami RetroGPU (scripts/fetch-retrogpu.sh).
#   run.sh [-p] NAZWA tNN... [--v3 | --v3clip | --v1]     -p: najpierw wyślij biblioteki i CONFORM.EXE;
#                                  --v3: przez glide3x.dll (ct3.c), --v1: przez glide.dll (ct1.c)
cd "$(dirname "$0")/../.." || exit 1
t() { python3 -I tools/tecra/tecractl.py "$@"; }
d='C:\TRIDTEST\GLIDE'
if [ "$1" = -p ]; then
    shift
    t mkdir "$d" >/dev/null 2>&1
    t put glide/build/glide2x.dll "$d\\GLIDE2X.DLL" | tail -1
    t put glide/build/glide3x.dll "$d\\GLIDE3X.DLL" | tail -1
    t put glide/build/glide.dll "$d\\GLIDE.DLL" | tail -1
    t put glide/tests/build/conform.exe "$d\\CONFORM.EXE" | tail -1
fi
o=work/results/glide/$1
shift
mkdir -p "$o"
t run --guard --timeout 120 "$d\\CONFORM.EXE $*" 2>&1 | tail -1
t get "$d\\CT.LOG" "$o/ct.log" >/dev/null || exit 1
t get 'C:\TRIDTEST\GLIDE.LOG' "$o/glide.log" >/dev/null 2>&1
t get "$d\\CT.IMG" "$o/ct.img" >/dev/null || exit 1
tr -d '\r' < "$o/ct.log" | grep -aE 'FAIL|EXC|MISSING|DONE [^0]|SKIP'
tr -d '\r' < "$o/glide.log" | grep -aE '^(cb|comb|tex|lfb|api|draw|hang):|^hw: lista nie' | sort | uniq -c
ct=work/ext/RetroGPU/glide/tests/conform
python3 -I glide/tests/imgcmp.py $ct/ref/voodoo "$o" $ct/manifest.json "$@"
