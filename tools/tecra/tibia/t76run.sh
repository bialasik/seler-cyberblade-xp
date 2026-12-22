#!/bin/sh
# t76run.sh POLECENIE [NAZWA] [sekundy]
#
# Tibia 7.6 z pulpitu Tecry (TIBIA\Tibia76\tibia76) z lokalnym serwerem YurOTS
# (TIBIA\YurOTS By Krysiek\ots) przez T76GO.EXE (tools/tecra/bench/t76go.c):
#
#   start             serwer (gdy nie działa, czeka na port 7171), klient, adres serwera
#                     logowania 192.168.1.82 w pamięci klienta (zamiast IP changera), logowanie
#                     111111/tibia, pierwsza postać; zrzuty menu i gry
#   menu NAZWA [S]    klient bez logowania (uruchamia, gdy nie działa), pomiar w menu
#   measure NAZWA [S] pomiar w bieżącym stanie (w grze po start): FPS klienta co 1 s przez S
#                     sekund (domyślnie 15), liczniki callbacków HAL-a, zrzut; zmienna T76PRE
#                     to kroki T76GO przed pomiarem, np. T76PRE="mouse 1020 760" (kursor z okna)
#   stop              wylogowanie i zamknięcie klienta; serwer zostaje
#   stopserver        zamyka też serwer
#
# Wyniki: work/results/t76/NAZWA.txt (przebieg T76GO), NAZWA.bmp (zrzut), NAZWA.t76 (liczniki,
# tools/tecra/tibia/t76stats.py). Okno gry ma rozmiar z Tibia.cfg (WindowedMode).
cd "$(dirname "$0")/../../.." || exit 1
cmd=$1; name=${2:-t76}; secs=${3:-15}
out=work/results/t76; mkdir -p $out
exe=tools/tecra/bench/build/t76go.exe
T() { python3 -I tools/tecra/tecractl.py --agent-timeout 60 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
[ -f $exe ] || (cd tools/tecra/bench && make build/t76go.exe >/dev/null) || exit 1
T put $exe 'C:\TRIDTEST\T76GO.EXE' >/dev/null
go() {   # go LIMIT_S KROKI...
  lim=$1; shift
  T rm 'C:\TRIDTEST\T76GO.TXT' >/dev/null
  T run --timeout "$lim" --cwd 'C:\TRIDTEST' 'C:\TRIDTEST\T76GO.EXE' 'C:\TRIDTEST\T76GO.TXT' "$@" | sed 's/^/  /'
  T get 'C:\TRIDTEST\T76GO.TXT' $out/$name.txt >/dev/null && cat $out/$name.txt
}
fetch() {   # fetch PLIK_NA_TECRZE PLIK_LOKALNY
  T get "$1" "$2" >/dev/null && T rm "$1" >/dev/null
}
case $cmd in
  start)
    go 400 server client ip 192.168.1.82 shot 'C:\TRIDTEST\T76M.BMP' \
      login 111111 tibia wait 3000 shot 'C:\TRIDTEST\T76G.BMP'
    fetch 'C:\TRIDTEST\T76M.BMP' $out/$name-menu.bmp
    fetch 'C:\TRIDTEST\T76G.BMP' $out/$name-game.bmp
    ;;
  menu)
    go $((secs + 120)) client wait 5000 fps "$secs" 'C:\TRIDTEST\T76.T76' shot 'C:\TRIDTEST\T76.BMP'
    fetch 'C:\TRIDTEST\T76.T76' $out/$name.t76
    fetch 'C:\TRIDTEST\T76.BMP' $out/$name.bmp
    python3 -I tools/tecra/tibia/t76stats.py $out/$name.t76
    ;;
  measure)
    go $((secs + 60)) $T76PRE fps "$secs" 'C:\TRIDTEST\T76.T76' shot 'C:\TRIDTEST\T76.BMP'
    fetch 'C:\TRIDTEST\T76.T76' $out/$name.t76
    fetch 'C:\TRIDTEST\T76.BMP' $out/$name.bmp
    python3 -I tools/tecra/tibia/t76stats.py $out/$name.t76
    ;;
  stop) go 60 close ;;
  stopserver) go 60 close stopserver ;;
  *) sed -n '2,20p' "$0"; exit 2 ;;
esac
