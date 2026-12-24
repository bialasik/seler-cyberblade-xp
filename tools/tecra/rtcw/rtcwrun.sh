#!/bin/sh
# rtcwrun.sh NAZWA [DEMO]          timedemo nagranego dema (domyślnie tecra1)
# rtcwrun.sh -rec DEMO [MAPA]      nagranie dema przez gracza (domyślnie mapa escape1)
#
# Return to Castle Wolfenstein, demo jednoosobowe (archive.org WolfSPDemo, C:\Program Files\
# Return to Castle Wolfenstein DEMO) na Tecrze, 640x480x16 w pełnym ekranie. W paczce nie ma
# nagranych dem, a silnik ma record/demo/timedemo jak Quake 3, więc pomiar to timedemo własnego
# dema w DEMOMAIN\demos (kopia w work/results/rtcw/demos).
#
# Nagrywanie (-rec): gra startuje na mapie z g_synchronousClients 1 (wymagane do równego
# timedemo). Gracz klika strzałkę po wczytaniu, naciska F11 (record DEMO), gra ok. minuty,
# naciska F12 (stoprecord) i wychodzi z gry. Limit 15 minut.
#
# Pomiar: +set timedemo 1 +demo DEMO; LOGWAIT.EXE czeka w logu konsoli (logfile 2) na wynik
# „N frames, S seconds: F fps” i wpisuje quit. com_recommendedSet 1: gra nie wykonuje
# zalecanych ustawień (lowVidhighCPU.cfg: 32 bity koloru, oświetlenie wierzchołkowe, picmip 2).
# Stan 20.12.2026: nagrywanie działa (tecra1.dm_49 na escape1), ale odtwarzanie w wersji demo
# za każdym razem kończy grę po „LOADING... WolfPlayer”, przed końcem CL_InitCGame (bez błędu
# w logu), więc pomiaru tym skryptem jeszcze nie ma.
# Pliki: work/results/rtcw/NAZWA.qcon (konsola gry), NAZWA.tridgl (log ICD).
cd "$(dirname "$0")/../../.." || exit 1
. tools/tecra/logon.sh
out=work/results/rtcw; mkdir -p $out/demos
G='C:\PROGRA~1\RETURN~1'
V='+set r_mode 3 +set r_fullscreen 1 +set r_colorbits 16 +set r_depthbits 16 +set r_stencilbits 0 +set com_recommendedSet 1 +set r_vertexlight 0'
T() { python3 -I tools/tecra/tecractl.py --agent-timeout 1000 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
T rm "$G\\DEMOMAIN\\WCONSOLE.LOG" >/dev/null
T rm 'C:\TRIDTEST\TRIDGL.LOG' >/dev/null
if [ "$1" = -rec ]; then
    demo=${2:-tecra1}; map=${3:-escape1}
    c=${TMPDIR:-/tmp}/rtcwrec.$$; printf 'set g_synchronousClients 1\r\nbind F11 "record %s"\r\nbind F12 "stoprecord"\r\n' "$demo" > $c
    T put $c "$G\\DEMOMAIN\\TECRAREC.CFG" >/dev/null; rm -f $c
    T run --timeout 960 --cwd "$G" 'C:\TRIDTEST\LOGWAIT.EXE' 900 "$G\\DEMOMAIN\\WCONSOLE.LOG" NIEMATAKIEGO \
      "$G\\WOLFSP~1.EXE" +set logfile 2 $V +exec tecrarec.cfg +spmap "$map" | grep '^RUN' | sed 's/.*: kod/  kod/'
    T ls "$G\\DEMOMAIN\\DEMOS" | grep -i "$demo" | while read -r _ s l; do
        T get "$G\\DEMOMAIN\\DEMOS\\$s" "$out/demos/$l" | grep '^GET'
    done
    exit 0
fi
name=$1; demo=${2:-tecra1}
T run --timeout 600 --cwd "$G" 'C:\TRIDTEST\LOGWAIT.EXE' 540 "$G\\DEMOMAIN\\WCONSOLE.LOG" 'seconds:' \
  "$G\\WOLFSP~1.EXE" +set logfile 2 $V +set timedemo 1 +demo "$demo" | grep '^RUN' | sed 's/.*: kod/  kod/'
T get "$G\\DEMOMAIN\\WCONSOLE.LOG" $out/$name.qcon >/dev/null
T get 'C:\TRIDTEST\TRIDGL.LOG' $out/$name.tridgl >/dev/null 2>&1
printf '%-14s ' "$name"; tr -d '\r' < $out/$name.qcon | grep 'seconds:' | tail -1
