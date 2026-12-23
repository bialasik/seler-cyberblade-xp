#!/bin/sh
# Rozpoznanie sprzętu dla Glide (docs-pl/43, etap V0): GLDPROBE.EXE grupa po grupie.
#   gldprobe.sh [-p] GRUPA...     -p: najpierw wyślij program
cd "$(dirname "$0")/../../.." || exit 1
t() { python3 -I tools/tecra/tecractl.py "$@"; }
o=work/results/glide/v0
mkdir -p $o
if [ "$1" = -p ]; then
    shift
    t put tools/tecra/bench/build/gldprobe.exe 'C:\TRIDTEST\GLDPROBE.EXE' | tail -1
fi
for g in "$@"; do
    t run --guard --timeout 20 "C:\\TRIDTEST\\GLDPROBE.EXE C:\\TRIDTEST\\GLDP_$g.TXT $g" 2>&1 | tail -1
    t get "C:\\TRIDTEST\\GLDP_$g.TXT" $o/$g.txt >/dev/null || exit 1
    iconv -f latin1 -t utf8 $o/$g.txt
done
