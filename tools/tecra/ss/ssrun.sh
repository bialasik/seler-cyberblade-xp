#!/bin/sh
# ssrun.sh NAZWA [SEKUNDY]
#
# Serious Sam: The First Encounter Demo (archive.org SeriousSamDemo, C:\Program Files\Croteam\
# Serious Sam Demo) na Tecrze. Gra nie ma polecenia odtwarzania dema z wiersza poleceń, więc
# pomiar to stały przebieg: intro i dema odtwarzane automatycznie w menu (sam_bAutoPlayDemos=1,
# Demos\Auto-*.dem) przez SEKUNDY (domyślnie 150), potem LOGWAIT.EXE zamyka grę (WM_CLOSE).
# Wynik: liczba klatek i średni czas klatki z logu ICD (włącza go logon.sh).
# Pliki: work/results/ss/NAZWA.log (log gry, cp1250) i NAZWA.tridgl (log ICD).
cd "$(dirname "$0")/../../.." || exit 1
. tools/tecra/logon.sh
name=$1; secs=${2:-150}
out=work/results/ss; mkdir -p $out
G='C:\PROGRA~1\CROTEAM\SERIOU~1'
T() { python3 -I tools/tecra/tecractl.py --agent-timeout $((secs + 120)) "$@" 2>&1 | grep -v "^czekam\|^agent "; }
# DEMO32.EXE: reklama, którą demo uruchamia przy wyjściu z gry; zostaje w tle, zabiera grze
# fokus (sam_iMaxFPSInactive) i pamięć wideo, więc następny przebieg jest dwa razy wolniejszy.
T run --timeout 30 'C:\TRIDTEST\PSLIST.EXE' 'C:\TRIDTEST\PS.TXT' DEMO32.EXE >/dev/null
T put tools/tecra/ss/ssbench.ini "$G\\SCRIPTS\\SSBENCH.INI" >/dev/null
T rm 'C:\TRIDTEST\TRIDGL.LOG' >/dev/null
T run --timeout $((secs + 60)) --cwd "$G\\BIN" 'C:\TRIDTEST\LOGWAIT.EXE' -close "$secs" \
  "$G\\SERIOUSSAM.LOG" NIEMATAKIEGO "$G\\BIN\\SERIOUSSAM.EXE" +script 'Scripts\SSBench.ini' \
  | grep '^RUN' | sed 's/.*: kod/  kod/'
# Gra uruchamia DEMO32.EXE dopiero po wyjściu: do 20 s prób, aż zostanie zakończony.
for i in 1 2 3 4 5 6 7 8 9 10; do
    sleep 2
    T run --timeout 30 'C:\TRIDTEST\PSLIST.EXE' 'C:\TRIDTEST\PS.TXT' DEMO32.EXE >/dev/null
    T get 'C:\TRIDTEST\PS.TXT' $out/.ps.txt >/dev/null
    grep -qi 'DEMO32.EXE zakonczony' $out/.ps.txt && break
done
rm -f $out/.ps.txt
T get "$G\\SERIOUSSAM.LOG" $out/$name.log >/dev/null
T get 'C:\TRIDTEST\TRIDGL.LOG' $out/$name.tridgl >/dev/null
grep -a 'prof: klatek' $out/$name.tridgl | tail -1 | \
  awk -v n="$name" '{for(i=1;i<=NF;i++){if($i=="klatek")k=$(i+1); if($i=="średnio")u=$(i+1)}
       gsub(",","",k); printf "%-14s klatek %s, %s us na klatkę, %.1f fps\n", n, k, u, 1e6/u}'
