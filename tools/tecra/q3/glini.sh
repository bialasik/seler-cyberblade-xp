#!/bin/sh
# glini.sh "linia;linia;..." : zapisuje C:\TRIDTEST\TRIDGL.INI na Tecrze ([gl], log=1, null=0,
# vram=1 i podane linie). Bez argumentu: tylko [gl] log=0 (stan po testach, log nie pisze po SSD).
cd "$(dirname "$0")/../../.." || exit 1
tmp=$(mktemp -d) || exit 1
if [ $# -eq 0 ]; then
    printf '[gl]\r\nlog=0\r\n' > "$tmp/TRIDGL.INI"
else
    { printf '[gl]\r\nlog=1\r\nnull=0\r\nvram=1\r\n'; echo "$1" | tr ';' '\n' | sed 's/$/\r/'; } > "$tmp/TRIDGL.INI"
fi
python3 -I tools/tecra/tecractl.py --agent-timeout 60 put "$tmp/TRIDGL.INI" 'C:\TRIDTEST\TRIDGL.INI' 2>&1 | grep -v "^czekam\|^agent "
rm -rf "$tmp"
