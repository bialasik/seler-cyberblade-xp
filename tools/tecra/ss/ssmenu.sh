#!/bin/sh
# ssmenu.sh NAZWA [SEKUNDY] [WPISY_INI...]
#
# Serious Sam: The First Encounter Demo w menu głównym (bez automatycznych dem,
# Scripts\SSMenu.ini: sam_bAutoPlayDemos = 0) przez SEKUNDY (domyślnie 60), potem LOGWAIT.EXE
# zamyka grę (WM_CLOSE). WPISY_INI (np. flip=0 lazyfinish=0) trafiają na ten przebieg do
# C:\TRIDTEST\TRIDGL.INI razem z log=1; poprzedni plik wraca po pomiarze.
# Wynik: przestoje układu (wpisy „lista nie została pobrana” / „nie skończyła się” z logu ICD),
# rozkład czasu klatek. Pliki: work/results/ss/NAZWA.log (log gry) i NAZWA.tridgl (log ICD).
cd "$(dirname "$0")/../../.." || exit 1
name=$1; secs=${2:-60}
if [ $# -ge 2 ]; then shift 2; else shift $#; fi
out=work/results/ss; mkdir -p $out
G='C:\PROGRA~1\CROTEAM\SERIOU~1'
T() { python3 -I tools/tecra/tecractl.py --agent-timeout $((secs + 120)) "$@" 2>&1 | grep -v "^czekam\|^agent "; }
ini=$out/.tridgl.ini.bak
T get 'C:\TRIDTEST\TRIDGL.INI' $ini >/dev/null || : > $ini
{ printf '[gl]\r\nlog=1\r\n'; for kv in "$@"; do printf '%s\r\n' "$kv"; done
  grep -v -i '^\[gl\]\|^log=' $ini | tr -d '\r' | awk '{ printf "%s\r\n", $0 }'; } > $out/.tridgl.ini
T put $out/.tridgl.ini 'C:\TRIDTEST\TRIDGL.INI' >/dev/null
T run --timeout 30 'C:\TRIDTEST\PSLIST.EXE' 'C:\TRIDTEST\PS.TXT' DEMO32.EXE >/dev/null
T put tools/tecra/ss/ssmenu.ini "$G\\SCRIPTS\\SSMENU.INI" >/dev/null
T rm 'C:\TRIDTEST\TRIDGL.LOG' >/dev/null
T run --timeout $((secs + 60)) --cwd "$G\\BIN" 'C:\TRIDTEST\LOGWAIT.EXE' -close "$secs" \
  "$G\\SERIOUSSAM.LOG" NIEMATAKIEGO "$G\\BIN\\SERIOUSSAM.EXE" +script 'Scripts\SSMenu.ini' \
  | grep '^RUN' | sed 's/.*: kod/  kod/'
# Reklama DEMO32.EXE startuje po wyjściu z gry (ssrun.sh): do 20 s prób.
for i in 1 2 3 4 5 6 7 8 9 10; do
    sleep 2
    T run --timeout 30 'C:\TRIDTEST\PSLIST.EXE' 'C:\TRIDTEST\PS.TXT' DEMO32.EXE >/dev/null
    T get 'C:\TRIDTEST\PS.TXT' $out/.ps.txt >/dev/null
    grep -qi 'DEMO32.EXE zakonczony' $out/.ps.txt && break
done
rm -f $out/.ps.txt
T put $ini 'C:\TRIDTEST\TRIDGL.INI' >/dev/null
T get "$G\\SERIOUSSAM.LOG" $out/$name.log >/dev/null
T get 'C:\TRIDTEST\TRIDGL.LOG' $out/$name.tridgl >/dev/null
echo "$name ($*): przestoje układu $(grep -a -c 'nie została pobrana\|nie skończyła się' $out/$name.tridgl)"
grep -a 'prof: klatek\|prof: klatki <' $out/$name.tridgl | cut -c10-
