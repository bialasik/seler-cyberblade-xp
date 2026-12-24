#!/bin/sh
# rules.sh        komu pokazują się biblioteki Glide (docs-pl/43, sekcja 3)
#
# GLRULE.EXE (LoadLibrary) i GLRULES.EXE (import na stałe) uruchamiane z katalogów gier na Tecrze, więc
# biblioteka przeszukuje prawdziwe pliki tych gier. Same gry nie startują, ekran się nie zmienia.
# Pliki testu są na końcu usuwane. Logi: work/results/glide/rules/.
cd "$(dirname "$0")/../.." || exit 1
o=work/results/glide/rules; mkdir -p $o; rm -f $o/log.txt
t() { python3 -I tools/tecra/tecractl.py --agent-timeout 60 "$@" 2>&1 | grep -v "^czekam\|^agent "; }
b=glide/tests/build; tmp=$(mktemp); bad=0
ini() { { printf '[glide]\r\nlog=1\r\n'; for l in "$@"; do printf '%s\r\n' "$l"; done; } > "$tmp"; t put "$tmp" 'C:\TRIDTEST\GLIDE.INI' >/dev/null; }
# want KATALOG PROGRAM WYNIK OPIS
want() {
    r=$(t run --timeout 60 --cwd "$1" $1\\$2); c=$(echo "$r" | sed -n 's/.*: kod \([0-9]*\) .*/\1/p')
    s=$(echo "$r" | sed -n 's/.*), \(.* s\)$/\1/p')
    [ "$c" = "$3" ] && k=OK || { k=ŹLE; bad=$((bad + 1)); }
    printf '%-4s %-18s %-22s wynik %s, oczekiwany %s  %7s  %s\n' $k "$1" "$2" "${c:-brak}" "$3" "$s" "$4"
    t get 'C:\TRIDTEST\GLIDE.LOG' "$tmp" >/dev/null; tr -d '\r' < "$tmp" | grep -a '^rules' >> $o/log.txt
}
dirs='C:\OFDEMO C:\HLDEMO C:\Q2DEMO C:\Q3ADEMO C:\CARMA2 C:\PANDY C:\TRIDTEST\GLIDE'
glide/tests/deploy.sh
for d in $dirs; do t put $b/glrule.exe "$d\\GLRULE.EXE" >/dev/null; done
t put $b/glrules.exe 'C:\OFDEMO\GLRULES.EXE' >/dev/null
t put $b/glrule.exe 'C:\CARMA2\GL_3DFX.EXE' >/dev/null; t put $b/glrule.exe 'C:\PANDY\GL_3DFX.EXE' >/dev/null
old=$(mktemp); t get 'C:\TRIDTEST\GLIDE.INI' "$old" >/dev/null        # wybór gier ze strony „Glide” wraca po przebiegu
[ -s "$old" ] || printf '[glide]\r\nlog=1\r\n' > "$old"
ini
want 'C:\OFDEMO'  GLRULE.EXE 0 "ma OpenGL i Direct3D"
want 'C:\OFDEMO'  GLRULE.EXE 0 "drugi raz, z zapisanego wyniku"
want 'C:\HLDEMO'  GLRULE.EXE 0 "ma OpenGL i Direct3D"
want 'C:\Q2DEMO'  GLRULE.EXE 0 "ma OpenGL"
want 'C:\Q3ADEMO' GLRULE.EXE 0 "ma OpenGL"
want 'C:\CARMA2'  GLRULE.EXE 0 "ma Direct3D"
want 'C:\CARMA2'  GL_3DFX.EXE 1 "osobny program dla 3dfx"
want 'C:\TRIDTEST\GLIDE' GLRULE.EXE 1 "nic poza Glide"
want 'C:\OFDEMO'  GLRULES.EXE 1 "import na stałe"
want 'C:\OFDEMO'  'GLRULE.EXE GLIDE3X.DLL' 0 "3.x: ma OpenGL i Direct3D"
want 'C:\TRIDTEST\GLIDE' 'GLRULE.EXE GLIDE3X.DLL' 1 "3.x: nic poza Glide"
want 'C:\OFDEMO'  'GLRULE.EXE GLIDE.DLL' 0 "2.1.1: ma OpenGL i Direct3D"
want 'C:\PANDY'   'GLRULE.EXE GLIDE.DLL' 0 "2.1.1: gra ma też kod Direct3D"
want 'C:\PANDY'   'GL_3DFX.EXE GLIDE.DLL' 1 "2.1.1: nasza, choć obok leży glide.dll od 3dfx"
t get 'C:\TRIDTEST\GLIDE.INI' $o/auto.ini >/dev/null
ini '[games]' 'glrule.exe=1' 'C:\HLDEMO\GLRULE.EXE=0'
want 'C:\OFDEMO'  GLRULE.EXE 1 "wpis z nazwą programu"
want 'C:\HLDEMO'  GLRULE.EXE 0 "pełna ścieżka przed nazwą"
ini rules=0
want 'C:\OFDEMO'  GLRULE.EXE 1 "wszystkie gry"
ini rules=0 '[games]' 'glrule.exe=0'
want 'C:\OFDEMO'  GLRULE.EXE 0 "wszystkie gry, wpis ukrywa"
ini rules=2
want 'C:\TRIDTEST\GLIDE' GLRULE.EXE 0 "żadna gra"
ini rules=2 '[games]' 'C:\OFDEMO\GLRULE.EXE=1'
want 'C:\OFDEMO'  GLRULE.EXE 1 "żadna gra, wpis pokazuje"
for d in $dirs; do t rm "$d\\GLRULE.EXE" >/dev/null; done
t rm 'C:\OFDEMO\GLRULES.EXE' 'C:\CARMA2\GL_3DFX.EXE' 'C:\PANDY\GL_3DFX.EXE' >/dev/null
t put "$old" 'C:\TRIDTEST\GLIDE.INI' >/dev/null; rm -f "$tmp" "$old"
cat $o/log.txt; echo "niezgodnych: $bad"; [ $bad = 0 ]
