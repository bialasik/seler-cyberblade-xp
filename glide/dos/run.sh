#!/bin/sh
# Testy zgodności Glide w trybie MS-DOS: Tecra już w DOS-ie (tools/tecra/dos.py enter), wyniki w
# work/results/glide/NAZWA, porównanie ze wzorcami RetroGPU jak w ../tests/run.sh.
#   run.sh [-p] NAZWA tNN...       -p: najpierw wyślij CONFORM.EXE i DOS32A.EXE (wolny extender, work/ext/dos32a)
#   DOSHOST='--host IP:PORT --token T' run.sh ...       inny adres, np. emulator
cd "$(dirname "$0")/../.." || exit 1
d() { python3 -I tools/tecra/dos.py $DOSHOST -t "$@"; }
r='C:\TRIDTEST\DOS\CT'
if [ "$1" = -p ]; then
    shift
    d "mkdir=$r" >/dev/null 2>&1
    d "put=glide/dos/build/CONFORM.EXE|$r\\CONFORM.EXE" "put=work/ext/dos32a/DOS32A.EXE|$r\\DOS32A.EXE" | tail -1
fi
o=work/results/glide/$1
shift
mkdir -p "$o"
echo "$*" > "$o/ct.cmd"
d 'mkdir=C:\TRIDTEST\GLIDE' >/dev/null 2>&1
d "put=$o/ct.cmd|C:\\TRIDTEST\\GLIDE\\CT.CMD" "run=$r|DOS32A.EXE CONFORM.EXE" "wait=${W:-50}" | tail -1
d "get=C:\\TRIDTEST\\GLIDE\\CT.LOG|$o/ct.log" "get=C:\\TRIDTEST\\GLIDE.LOG|$o/glide.log" \
  "get=C:\\TRIDTEST\\GLIDE\\CT.IMG|$o/ct.img" >/dev/null || exit 1
tr -d '\r' < "$o/ct.log" | grep -aE 'FAIL|EXC|MISSING|DONE [^0]|SKIP'
tr -d '\r' < "$o/glide.log" | grep -aE '^(cb|comb|tex|lfb|api|draw|hang):|^hw: lista nie' | sort | uniq -c
ct=work/ext/RetroGPU/glide/tests/conform
python3 -I glide/tests/imgcmp.py $ct/ref/voodoo "$o" $ct/manifest.json "$@"
