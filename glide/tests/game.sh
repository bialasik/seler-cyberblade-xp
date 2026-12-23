#!/bin/sh
# game.sh NAZWA LIMIT_S KATALOG PROGRAM [klucz=wartość ...]
#
# Dowolna gra na Tecrze z naszą glide2x.dll w katalogu gry, najwyżej LIMIT_S sekund. Opcje trafiają do
# GLIDE.INI ([glide], log=1) tylko na czas przebiegu. Biblioteka gry, jeśli jest, wraca na miejsce.
# STEER='krok krok ...' prowadzi grę przez menu (kroki w steer.c), wtedy PROGRAM może mieć argumenty po
# znaku ?. Wyniki: work/results/glide/games/NAZWA.glide i obrazy, gdy shot=N; ze STEER także
# NAZWA.steer i zrzuty ekranu NAZWA/sN.png; z trace=N zapis klatki NAZWA.trace dla voodoo.py.
cd "$(dirname "$0")/../.." || exit 1
name=$1; limit=$2; dir=$3; exe=$4; shift 4
o=work/results/glide/games; mkdir -p $o
t() { python3 -I tools/tecra/tecractl.py --agent-timeout 60 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
ini=$(mktemp); printf '[glide]\r\nlog=1\r\n' > "$ini"
for l in "$@"; do printf '%s\r\n' "$l" >> "$ini"; done
t put "$ini" 'C:\TRIDTEST\GLIDE.INI' >/dev/null
old=0; t ls "$dir" | grep -qi ' GLIDE2X.DLL' && { old=1; t cp "$dir\\GLIDE2X.DLL" "$dir\\GLIDE2X.OLD" >/dev/null; }
t put glide/build/glide2x.dll "$dir\\GLIDE2X.DLL" | tail -1
t rm 'C:\TRIDTEST\GLIDE.LOG' >/dev/null; t rm 'C:\TRIDTEST\GLSHOT.IMG' >/dev/null
if [ -n "$STEER" ]; then
    t put glide/tests/build/steer.exe 'C:\TRIDTEST\GLIDE\STEER.EXE' >/dev/null
    t put glide/tests/build/keyinj.vxd 'C:\TRIDTEST\GLIDE\KEYINJ.VXD' >/dev/null
    # shellcheck disable=SC2086
    t run --guard --timeout "$limit" --cwd "$dir" 'C:\TRIDTEST\GLIDE\STEER.EXE' "$dir" "$exe" $STEER | tail -1 | cut -c1-200
    t get 'C:\TRIDTEST\GLIDE\STEER.LOG' "$o/$name.steer" >/dev/null; iconv -f utf-8 -t utf-8 -c "$o/$name.steer"
    mkdir -p "$o/$name"
    for s in $STEER; do
        case $s in s*) n=${s#s}; t get "C:\\TRIDTEST\\GLIDE\\S$n.BMP" "$o/$name/s$n.bmp" >/dev/null &&
            sips -s format png "$o/$name/s$n.bmp" --out "$o/$name/s$n.png" >/dev/null && rm "$o/$name/s$n.bmp"
            t rm "C:\\TRIDTEST\\GLIDE\\S$n.BMP" >/dev/null;; esac
    done
else
    t run --guard --timeout "$limit" --cwd "$dir" "$dir\\$exe" | tail -1
fi
t get 'C:\TRIDTEST\GLIDE.LOG' "$o/$name.glide" >/dev/null
if grep -q '^shot=' "$ini"; then
    t get 'C:\TRIDTEST\GLSHOT.IMG' "$o/$name.img" >/dev/null && python3 -I glide/tests/shots.py "$o/$name.img" "$o/$name"
fi
if grep -q '^trace=' "$ini"; then               # klatka dla voodoo.py
    t get 'C:\TRIDTEST\GLTRACE.BIN' "$o/$name.trace" >/dev/null; t rm 'C:\TRIDTEST\GLTRACE.BIN' >/dev/null
fi
if [ $old = 1 ]; then t cp "$dir\\GLIDE2X.OLD" "$dir\\GLIDE2X.DLL" >/dev/null; t rm "$dir\\GLIDE2X.OLD" >/dev/null
else t rm "$dir\\GLIDE2X.DLL" >/dev/null; fi
printf '[glide]\r\nlog=1\r\n' > "$ini"; t put "$ini" 'C:\TRIDTEST\GLIDE.INI' >/dev/null; rm -f "$ini"
tr -d '\r' < "$o/$name.glide" | grep -aE '^(rules|cb|comb|tex|lfb|api|draw|win: Set|grSst|pomiar)' | sort | uniq -c
