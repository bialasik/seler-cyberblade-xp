#!/bin/sh
# ofgl.sh NAZWA [klucz=wartość ...] [-- argumenty gry]
#
# Opposing Force Demo (timedemo blast) przez własny sterownik gry gldrv\3dfxgl.dll, czyli MiniGL
# 3dfx na naszej glide2x.dll (deploy.sh). GLIDE.INI z podanymi opcjami trafia na Tecrę tylko na czas
# przebiegu. Wyniki: work/results/glide/games/NAZWA.{qcon,glide}, obrazy, gdy shot=N, a z trace=N
# zapis klatki NAZWA.trace dla voodoo.py.
cd "$(dirname "$0")/../.." || exit 1
name=$1; shift
o=work/results/glide/games; mkdir -p $o
t() { python3 -I tools/tecra/tecractl.py --agent-timeout 120 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
old=$(mktemp); t get 'C:\TRIDTEST\GLIDE.INI' "$old" >/dev/null        # wybór gier ze strony „Glide” wraca po przebiegu
[ -s "$old" ] || printf '[glide]\r\nlog=1\r\n' > "$old"
ini=$(mktemp); printf '[glide]\r\nlog=1\r\nrules=0\r\n' > "$ini"
while [ $# -gt 0 ] && [ "$1" != -- ]; do printf '%s\r\n' "$1" >> "$ini"; shift; done
[ "$1" = -- ] && shift
t put "$ini" 'C:\TRIDTEST\GLIDE.INI' >/dev/null
glide/tests/deploy.sh
t rm 'C:\TRIDTEST\GLIDE.LOG' >/dev/null
t rm 'C:\TRIDTEST\GLSHOT.IMG' >/dev/null
tools/tecra/of/ofrun.sh "$name" "${DEMO:-blast}" +toggleconsole -gldrv 3dfxgl.dll "$@"
cp "work/results/of/$name.qcon" "$o/$name.qcon"
t get 'C:\TRIDTEST\GLIDE.LOG' "$o/$name.glide" >/dev/null
if grep -q '^shot=' "$ini"; then
    t get 'C:\TRIDTEST\GLSHOT.IMG' "$o/$name.img" >/dev/null && python3 -I glide/tests/shots.py "$o/$name.img" "$o/$name"
fi
if grep -q '^trace=' "$ini"; then               # klatka dla voodoo.py
    t get 'C:\TRIDTEST\GLTRACE.BIN' "$o/$name.trace" >/dev/null; t rm 'C:\TRIDTEST\GLTRACE.BIN' >/dev/null
fi
t put "$old" 'C:\TRIDTEST\GLIDE.INI' >/dev/null; rm -f "$ini" "$old"
tr -d '\r' < "$o/$name.glide" | grep -aE '^(cb|comb|tex|lfb|api|draw|win: Set|grSst)' | sort | uniq -c
tr -d '\r' < "$o/$name.glide" | grep -aE '^pomiar|średnio|kickwait|flipwait|xferwait|układ'
