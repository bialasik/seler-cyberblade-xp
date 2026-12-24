#!/bin/sh
# replay.sh ZAPIS.hang RAZY TRYB [TRYB ...]
#
# Odtwarza na Tecrze listę zapisaną przy zawieszeniu (GLHANG.BIN, glide/hang.c) RAZY razy dla każdego trybu
# rmode (0 bez zmian, bity w replay.c) i podaje liczbę zawieszeń. Biblioteka resetuje układ po każdym.
# RINI="rscan=1 rtris=3": dodatkowe wpisy GLIDE.INI (replay.c).
cd "$(dirname "$0")/../.." || exit 1
bin=$1; n=$2; shift 2
d='C:\TRIDTEST\GLIDE'; o=work/results/glide/replay; mkdir -p $o
t() { python3 -I tools/tecra/tecractl.py --agent-timeout 30 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
t put "$bin" 'C:\TRIDTEST\GLPLAY.BIN' >/dev/null; t put glide/build/glide2x.dll "$d\\GLIDE2X.DLL" >/dev/null
t put glide/tests/build/conform.exe "$d\\CONFORM.EXE" >/dev/null
old=$(mktemp); t get 'C:\TRIDTEST\GLIDE.INI' "$old" >/dev/null        # wybór gier ze strony „Glide” wraca po przebiegu
[ -s "$old" ] || printf '[glide]\r\nlog=1\r\n' > "$old"
ini=$(mktemp)
for m in "$@"; do
    printf '[glide]\r\nlog=1\r\nrules=0\r\nreplay=%s\r\nrmode=%s\r\n' "$n" "$m" > "$ini"
    for x in $RINI; do printf '%s\r\n' "$x"; done >> "$ini"
    t put "$ini" 'C:\TRIDTEST\GLIDE.INI' >/dev/null
    t run --guard --timeout 60 "$d\\CONFORM.EXE t34" | tail -1 | grep -v 'kod 0'
    t get 'C:\TRIDTEST\GLIDE.LOG' "$o/$m.log" >/dev/null; tr -d '\r' < "$o/$m.log" | grep -aE '^(replay|hang)'
done
t put "$old" 'C:\TRIDTEST\GLIDE.INI' >/dev/null; rm -f "$ini" "$old"
