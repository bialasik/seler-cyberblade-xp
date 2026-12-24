#!/bin/sh
# sdk.sh NAZWA 2|3 [OD DO [argumenty testów]]
#
# Programy testowe 3dfx z Glide2/Glide3 Diagnostics Kit (C:\3DFX\SDK2 i C:\3DFX\SDK3 na Tecrze, pobrane z
# archiwum 3dfx, poza repozytorium) przez nasze biblioteki. Każdy rysuje kilka klatek, zostaje jedna.
# SHOT=N: która klatka zostaje (domyślnie 4; testy 27 i 33 rysują tylko jedną).
# Wyniki: work/results/glide/sdk/NAZWA.{img,log,glide}. Porównanie zestawów 2.x i 3.x: sdkcmp.py.
cd "$(dirname "$0")/../.." || exit 1
name=$1; v=$2; from=${3:-0}; to=${4:-36}
[ $# -gt 4 ] && { shift 4; args=$*; } || args='-n 5'
o=work/results/glide/sdk; mkdir -p $o
t() { python3 -I tools/tecra/tecractl.py --agent-timeout 60 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
old=$(mktemp); t get 'C:\TRIDTEST\GLIDE.INI' "$old" >/dev/null        # wybór gier ze strony „Glide” wraca po przebiegu
[ -s "$old" ] || printf '[glide]\r\nlog=1\r\n' > "$old"
ini=$(mktemp); printf '[glide]\r\nlog=1\r\nrules=0\r\nshot=%d\r\n' "${SHOT:-4}" > "$ini"; t put "$ini" 'C:\TRIDTEST\GLIDE.INI' >/dev/null
t rm 'C:\TRIDTEST\GLIDE.LOG' >/dev/null
# shellcheck disable=SC2086
t run --guard --timeout 280 'C:\TRIDTEST\GLIDE\SDKRUN.EXE' "C:\\3DFX\\SDK$v" 'C:\TRIDTEST\GLIDE\SDK.IMG' "$from" "$to" $args | tail -1 | cut -c1-160
t get 'C:\TRIDTEST\GLIDE\SDK.IMG' "$o/$name.img" | tail -1; t get 'C:\TRIDTEST\GLIDE\SDK.LOG' "$o/$name.log" >/dev/null
t get 'C:\TRIDTEST\GLIDE.LOG' "$o/$name.glide" >/dev/null
t put "$old" 'C:\TRIDTEST\GLIDE.INI' >/dev/null; rm -f "$ini" "$old"
iconv -f cp1250 -t utf-8 "$o/$name.log" 2>/dev/null | tr -d '\r' | grep -v ': koniec, kod 0'
tr -d '\r' < "$o/$name.glide" | grep -aE '^(cb|comb|lfb|api|draw|hang|glide3|win: Set):?|brak' | sort | uniq -c
