# Quake III i koszt dwóch tekstur w rysowaniu świata

20.12.2026 · Tecra 8200 · CyberBlade XP 9910 · Windows 98 SE · Demo 1.11

## Co mierzymy

`demo001` w pełnym ekranie 1024×768 RGB565/Z16, profil jak w [32](32-pasy-z16.md).
`r_picmip 1`, GL_LINEAR_MIPMAP_NEAREST, światła dynamiczne, `flip=1`,
`lazyfinish=0`, `dither=0`, `cmdreuse=0`, `zskip=0`. W każdym przebiegu nowy
proces i ta sama prywatna DLL w `C:\TRIDTEST\MT35`. Zwykła kompilacja ICD
nie zawiera przełącznika `worldprobe`.

Za świat przyjmujemy rysowanie z dwiema teksturami, testem LEQUAL i zapisem Z,
bez mieszania, testu alfa, szablonu i przesunięcia Z. To przybliżenie obejmuje też
część tła. Nie identyfikujemy materiału po nazwie. ICD wciąż przygotowuje
obie tekstury, ich bloki stanu, oba zestawy UV i ten sam format wierzchołków.
Zmiana następuje w [rejestrach i komendzie trójkąta](../gl/hwtri.c).
Pozostałe stany, w tym przezroczyste warstwy, korzystają ze zwykłej ścieżki.
Warianty 1–6 celowo zmieniają obraz i służą wyłącznie do pomiaru.

[Próby](../tools/tecra/q3/worldprobe.inc) w kolejności 0, 1, 2, 3, 4, 5, 6 (A)
oraz 6, 2, 1, 0 (B). Gra raportuje 1346 klatek. Mierzymy ostatnie 1345
odstępów SwapBuffers. Dla każdej próby liczymy też średnią z tych samych
68 indeksów wybranych z najwolniejszych odstępów 6A0. Zmiana czasu względem
0 obejmuje cały przebieg, łącznie z wpływem równoległej pracy CPU i GPU.
Nie należy sumować oszczędności z różnych prób.

## Wyniki

Średnie z A i B dla wariantów powtórzonych. Dodatnia oszczędność oznacza
krótszy czas klatki. Warianty 3–5 mają po jednym pomiarze.

| worldprobe | Zmiana | FPS | Czas [ms] | Oszczędność [ms] | p99 [ms] | 68 wolnych [ms] |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 0 | punkt odniesienia | 25,3 | 39,62 | — | 80,87 | 72,07 |
| 1 | wyłączenie drugiej jednostki | 26,8 | 37,31 | 2,31 | 78,40 | 69,72 |
| 2 | wyłączenie obu jednostek | 28,0 | 35,70 | 3,92 | 77,60 | 68,39 |
| 3 | najbliższa próbka na drugiej | 25,3 | 39,64 | −0,02 | 80,66 | 72,03 |
| 4 | najbliższa próbka na pierwszej | 25,6 | 39,05 | 0,57 | 80,25 | 71,47 |
| 5 | drugi kombiner przekazuje poprzedni kolor, obie jednostki włączone | 25,3 | 39,62 | <0,01 | 80,58 | 72,02 |
| 6 | LOD +1 pierwszej tekstury z mipmapami | 26,2 | 38,18 | 1,44 | 79,52 | 70,73 |

W każdym przebiegu czasowym odnotowano 55 363 aktualizacje badanego stanu,
w tym 54 018 z MODULATE na drugiej jednostce. Pierwsza używała mipmap we
wszystkich, druga w 1345. Liczniki dotyczą aktualizacji stanu w procesie.
Liczba odrzuconych trójkątów była stała (1 790 370). Liczba trójkątów
raportowana dla całego procesu nie była identyczna. Wszystkie próby
czasowe zakończyły się bez przekroczeń limitu oczekiwania na GPU.

**Wniosek.** Wariant 5 praktycznie nie zmienił czasu mimo zmiany koloru.
Wariant 1 skrócił go o 5,83%. Samo uproszczenie działania kombinera ma
mały potencjał. Pomiar nie rozdziela kosztu odczytu pamięci, pracy cache
i stałego kosztu aktywnej jednostki. Wariant 6 wskazuje na znaczenie
rozmiaru próbkowanego poziomu pierwszej tekstury, ale pogarsza szczegółowość.
Wariant 2 skrócił czas o 9,89%. Do 35 FPS (28,57 ms) nadal brakuje 7,13 ms
nawet po wyłączeniu obu jednostek na wybranych powierzchniach. Nadal płacimy
za geometrię, odczyt i zapis Z, kolor i wszystkie pozostałe warstwy.

## Białe prostokąty na mapach światła

W osobnej kompilacji scan sprawdziliśmy hipotezę z [14 §4](14-opengl-mesa-i-koszt-klatki.md).
Dla każdego trójkąta po odrzuceniu tylnych ścian sprawdzamy prostokąt UV
drugiej tekstury powiększony o jeden teksel na każdym brzegu. W pamięci
RAM odczytujemy już skonwertowane wartości 16-bitowe. Wymagamy samych
0xFFFF. Próba 6S0 pomijała 104 655 trójkątów blisko brzegu. W końcowej
6T0 wystarczył niebiały teksel w części wspólnej prostokąta z teksturą,
żeby wykluczyć kandydata również na brzegu.

| Druga jednostka | Trójkąty | Suma pól geometrycznych [Mpix] |
| --- | ---: | ---: |
| MODULATE, niebiały teksel w prostokącie | 1 123 008 | 2830,98 |
| MODULATE, cały prostokąt biały | 0 | 0 |
| MODULATE, poza obsługiwanym formatem lub nierozstrzygnięte na brzegu | 0 | 0 |
| Inna operacja | 50 377 | 457,74 |

Wszystkie zbadane tekstury MODULATE na drugiej jednostce miały 128×128
i filtr bez mipmap. Na MODULATE przypada ok. 86% sumy pól tej grupy.
To pole przed nożyczkami i testem Z, z wielokrotnym pokryciem i możliwym
wyjściem poza ekran. Pojedynczy niebiały teksel mógł leżeć poza trójkątem.
Wynik wyklucza zysk dla tej konkretnej reguły prostokątnej w demo001.
Nie wyklucza mniejszych białych fragmentów.

**Kolejny pomiar.** Przy niezmienionych UV, LOD i filtrach porównać
rozmieszczenie tekstur bazowych oraz map światła w VRAM. Rozdzielić
koszt dostępu do danych od kosztu samego włączenia drugiej jednostki
próbą ze stałymi UV drugiej tekstury. Pełny obraz sprawdzać dla zmian
alokacji. Stałe UV służą wyłącznie do diagnozy.

## Kontrola

W GLBENCH jk w oknie 640×480 sprawdzono 11 scen na wariant. Wszystkie sumy Z
były zgodne z 0. Tylko scena 8 (q3) zmieniła kolor. W niej suma RGBA była
identyczna dla 1 i 5 (7319d7c5), inna niż w 0 (babe9c65). We wszystkich
trzech suma Z wyniosła 632f1dc5. Kontrola dotyczy scen GLBENCH. Nie porównano
pełnych obrazów dema.

## Odtworzenie

Budować w osobnych katalogach dla każdego wariantu. Wymagania jak dla
[zwykłego ICD](07-opengl.md). Na Tecrze katalog MT35 zawiera prywatne
QUAKE3.EXE, DEMOQ3 z kopią PAK0.PK3 i Q3CONFIG.CFG oraz TRIDGL.INI z sekcją
`[gl]`, `log=1` i `worldprobe=0`. Skrypt zapisuje kopię tego INI przed serią
i przywraca ją przy wyjściu. Przy kolejnych uruchomieniach użyć nowych liter serii.

```sh
make -C gl WORLD=probe B=../work/results/mt35/probe
make -C gl WORLD=scan B=../work/results/mt35/scan
python3 -I tools/tecra/tecractl.py put work/results/mt35/probe/tridgl.dll 'C:\TRIDTEST\MT35\TRIDGL.DLL'
tools/tecra/q3/worldrun.sh 6 A 0 1 2 3 4 5 6
tools/tecra/q3/worldrun.sh 6 B 6 2 1 0
python3 -I tools/tecra/tecractl.py put work/results/mt35/scan/tridgl.dll 'C:\TRIDTEST\MT35\TRIDGL.DLL'
tools/tecra/q3/worldrun.sh 6 T 0
python3 -I tools/tecra/frametimes.py --last 1345 work/results/mt35/6[AB]*.LOG
grep -a worldscan work/results/mt35/6T0.LOG | tail -5
```

Wyniki lokalne w `work/results/mt35`. Logi ICD narastają, liczy się ostatni proces.
W kompilacji scan dochodzi analiza tekstur w RAM. Wykluczamy jej czas z porównań.
