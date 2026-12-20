# Krótsze oczekiwanie w glFinish przez ograniczenie odczytów Z16

19.12.2026 · Tecra 8200 · CyberBlade XP 1023:9910 rev. 63h · Win98 SE

**Decyzja.** Zostawić domyślnie `zskip=0`. Opcja `zskip=4` pomaga
w 1024×768 szczególnie przy nakładających się efektach. W 640×480
obniża średnią liczbę klatek na sekundę.

W [pomiarze 31](31-kontynuacja-komend.md) końcowe oczekiwanie na GPU
w `glFinish` trwało ok. 13 ms przy 1024×768. Część tego czasu układ
potrzebuje na wykonanie ostatniej listy. Zysk mierzymy czasem całej klatki.
Samo przeniesienie oczekiwania do wcześniejszego wywołania zaniżyłoby licznik.
W tych próbach `glFinish` nadal czeka na zakończenie rysowania.

## Jak działa opcja

Nowe wartości `zskip` w sekcji `[gl]` wymagają przebudowanego ICD.
Domyślnie pozostaje 0. Wariant 4 włącza pasy, a 5 dodatkowo porównuje
granice z Z16 w karcie przed co szesnastą prezentacją. Odczyty w 5 są
kosztowne, do pomiarów wydajności służy 4. Warianty 1–3 opisano w
[W2.3](27-plan-wydajnosci.md).

1. Przy zapisie głębokości ICD utrzymuje w RAM dolne granice Z dla
   kafelków 16×16. Dla małych obrysów wystarcza minimum wierzchołków
   z zapasem. Dla większych przy gradiencie poniżej 512 jednostek Z16/px
   [zb_band_write](../gl/zband.h) dodaje ograniczenie z płaszczyzny.
   Kroki między kafelkami mają osiem bitów ułamkowych i są zaokrąglane
   w dół. Wewnętrzna pętla dodaje liczby całkowite. Zapisy o nieznanej
   głębokości obniżają granicę do zera.
2. Kandydat to trójkąt o polu od 16 384 px² przed nożyczkami, z mieszaniem,
   Z16, LESS albo LEQUAL, bez zapisu Z, szablonu i przesunięcia głębokości.
   Wyłączone są m.in. GL_FLAT i ścieżka `sqclip`. Po `alphaclip=2`
   uwzględniamy zawężone nożyczki.
3. Dla każdego poziomego pasa sprawdzamy kafelki w zasięgu trójkąta
   z zapasem dwóch pikseli przy przecięciu krawędzi. Górna granica Z
   trójkąta z zapasem musi przejść względem wszystkich dolnych granic.
   Przy LESS równość wymaga zachowania testu. Margines oparto na pomiarach
   interpolacji GLBENCH q z W2.3, przy 4 i 5 minimalny `zmargin` wynosi 8.
4. Sąsiednie pasy z tą samą decyzją łączymy. [zs_emit_bands](../gl/hwtri.c)
   emituje oryginalne wierzchołki w rozłącznych nożyczkach, w tej samej
   kolejności warstw. Wyłącza test Z wyłącznie w pasach z dowodem.
   Przy braku dowodu w całym trójkącie obowiązuje zwykła emisja.

## Odrzucony wariant z kolejką

Pierwsza wersja zapisywała XYZ w RAM i liczyła granice w czasie czekania
na pobranie poprzedniej listy. Pozostałe granice wyliczała przed pierwszym
dużym efektem. Z 2 501 434 zapisów zaledwie 63 805 (2,55%) udało się
przetworzyć podczas czekania. W `demo001` 1024×768 suma odstępów wzrosła
z 53,305 do 53,807 s mimo spadku końcowego oczekiwania z 13,35 do 9,89 ms.
Kolejkę i zmiany w pętli oczekiwania usunięto. Logi `Q1024A1`, `Q1024B1`.

## Sprawdzenie

Test hosta sprawdza przypadki LESS i LEQUAL, częściowy Clear, zmianę
pokolenia powierzchni, pas ochronny i losowe geometrie. Dla 160 241 prób
uzyskano 1581 częściowych podziałów. Test porównuje głębokość pikseli
z modelem referencyjnym. Sprawdza też, czy nowe granice po zapisie
nie przekroczyły granic W2.3. Przeszedł również z ASan i UBSan.

Nowa scena `GLBENCH i` w oknie 640×480 zawiera przesłonę i osiem warstw
z mieszaniem, naprzemiennie LESS i LEQUAL, nożyczki aplikacji i końcowy
trójkąt z zapisem Z. W 30 klatkach pomiaru średni czas spadł z 22,30 do
16,53 ms. Z rozgrzewką 496 trójkątów podzielono na 1488 pasów. Sumy
koloru `23cfda6a` i Z16 `a8b09c77` są zgodne w obu wersjach z przebiegiem
bazowym. Standardowy GLBENCH jk w pierwszej wersji miał zgodne 11/11
scen, ale bez kandydatów do podziału.

W obu wersjach `zskip=5` w Quake III przy 1024×768 wykonano po 86 kontroli
Z16. W każdej serii sprawdzono 264 192 kafelki, bez zawyżonej granicy
(`ZCHECK`, `TCHECK`). Ten odczyt sprawdza stan Z w wybranych momentach.
Nie porównywano pełnych obrazów gry. Zmiana nożyczek może zmienić
zaokrąglenia interpolacji, jak w [W2.1](27-plan-wydajnosci.md).

Wyniki lokalne w `work/results/z32`. Każdy log ICD zawiera też wcześniejsze
procesy, odczytujemy ostatni. `S0`, `S4` i `S42` to odpowiednio wzorzec,
kolejka i wersja końcowa sceny z przesłoną.

## Quake III Arena Demo 1.11

Prywatna DLL w `C:\TRIDTEST\Z32` z 19.12 o 21:03:23, identyczna dla A
(`zskip=0`) i B (`zskip=4`). Pełny ekran, RGB565/Z16, `demo001`, profil
Z jak w [31](31-kontynuacja-komend.md), `flip=1`, `lazyfinish=0`,
`cmdreuse=0`, `dither=0`, `log=1`, `frametimes=1`. Każdy pomiar rozpoczyna
nowy proces. Gra podaje FPS dla 1346 klatek. Suma i percentyle dotyczą
ostatnich 1345 odstępów. Kolumna 5% obejmuje te same 68 indeksów wybranych
z najwolniejszych klatek A1 w danej rozdzielczości. Licznik `finish` jest
średnią dla całego procesu wraz z rozruchem.

| Próba | FPS | Suma [s] | p95 / p99 [ms] | 5% [ms] | ≥40 ms | finish [ms] |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| T1024B1 | 25,6 | 52,59 | 56,7 / 77,0 | 68,16 | 466 | 11,99 |
| T1024A1 | 25,3 | 53,27 | 58,9 / 81,2 | 71,94 | 480 | 13,07 |
| T1024A2 | 25,2 | 53,34 | 59,0 / 80,8 | 72,02 | 486 | 13,21 |
| T1024B2 | 25,6 | 52,57 | 56,5 / 76,7 | 68,15 | 461 | 12,17 |
| T640B1 | 50,0 | 26,93 | 27,5 / 34,6 | 31,67 | 3 | 1,34 |
| T640A1 | 50,9 | 26,43 | 27,5 / 35,9 | 32,32 | 7 | 1,92 |

W 1024×768 oba powtórzenia z pasami skróciły czas dema. Średnia suma
odstępów spadła z 53,306 do 52,579 s (−1,36%, ok. 0,54 ms na klatkę).
W 68 najcięższych klatkach średnia spadła z 71,98 do 68,15 ms (−5,3%).
W odstępach 937–942 liczonych od zera spadła z 96,38 do 89,38 ms (−7,3%).
W obu próbach B log podaje 16 167 kandydatów, 10 195 trafień i 32 351
emisji dla tych trafień. `finish` spadł z 13,14 do 12,08 ms, a `kickwait`
z 10,79 do 9,55 ms. Część oszczędności zużywa sam sterownik na śledzenie
głębokości i dodatkowe emisje.

W 151 odstępach, w których wcześniejszy ślad z [14](14-opengl-mesa-i-koszt-klatki.md)
wskazuje co najmniej 2 Mpix mieszania z celem innym niż ONE, średnia
spadła z 60,42 do 57,72 ms (−4,5%). To porównanie tych samych numerów
klatek przy przesunięciu 0. Pole pochodzi z osobnej próby. W 673 szybkich
klatkach średnia pozostała na poziomie 31,8 ms.

W 640×480 wykonano jedną parę. Mimo poprawy p99 suma odstępów wzrosła
o 1,89%. Liczba uruchomień list wzrosła z 13 729 do 22 998. Dalsza praca
powinna ograniczyć śledzenie Z w scenach, w których CPU już nie nadąża
z przygotowaniem poleceń.

## Odtworzenie analizy

```sh
make -C gl
make -C tools/tecra/bench check
cc -std=c99 -O2 -Wall -Wextra -Werror tools/tecra/tests/zbound.c -o /tmp/zbound && /tmp/zbound
python3 -I tools/tecra/frametimes.py --last 1345 work/results/z32/T1024{A1,B1,A2,B2}.LOG
python3 -I tools/tecra/frametimes.py --last 1345 work/results/z32/T640{A1,B1}.LOG
python3 -I tools/tecra/q3/impact.py --lag 0 work/results/q3/q35-persp.tridgl work/results/z32/T1024{A1,B1,A2,B2}.LOG
```

## Powtórzenie po [ZPLACE](34-zplace.md) · 20.12.2026

W prywatnym Z32 na tej samej kompilacji ICD wykonano po cztery przebiegi
demo001 w kolejności A1, B1, B2, A2. A oznacza `zskip=0`, B oznacza
`zskip=4`. Pozostałe ustawienia jak wyżej. W kolumnie 5% wybrano 68
indeksów z **wcześniejszego** T1024A1 lub T640A1, niezależnie od nowej serii.
Czasy i liczba uruchomień list są średnimi z dwóch przebiegów danego wariantu.
Uruchomienia obejmują cały proces, czasy obejmują ostatnie 1345 odstępów.

| Tryb | FPS z konsoli (1 / 2) | Suma [s] | p99 [ms] | 5% [ms] | Uruchomienia list |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1024×768 A | 25,3 / 25,3 | 53,288 | 81,05 | 72,07 | 6456,5 |
| 1024×768 B | 25,6 / 25,6 | 52,556 | 76,75 | 68,17 | 6940,5 |
| 640×480 A | 50,9 / 51,0 | 26,409 | 36,81 | 32,14 | 13 758,5 |
| 640×480 B | 49,6 / 49,8 | 27,085 | 34,97 | 31,78 | 24 715,5 |

W 1024×768 pasy skróciły czas dema o 1,37%, najwolniejszej grupy
o 5,41%, a odstępów 937–942 o 7,40%. W 151 odstępach z dużym polem
mieszania według wcześniejszego śladu czas spadł z 60,44 do 57,71 ms.
W obu B log podaje 16 167 kandydatów, 10 195 trafień i 32 351 emisji.

W 640×480 czas dema wzrósł o 2,56% mimo poprawy p99 o 4,99%.
W obu B było 8229 kandydatów, 4725 trafień i 15 727 emisji.
Liczba uruchomień list wzrosła o ok. 80%. To uzasadnia osobny pomiar
kosztu podziałów i śledzenia Z. Zostawiamy domyślne 0.

Wszystkie procesy zakończyły się kodem 0, bez przekroczenia limitu GPU.
Nie wykonano porównania obrazów. Przywrócono prywatny INI i sprawdzono
zgodność bajtową. Logi i konsole gry są w `work/results/q3z34`.

```sh
python3 -I tools/tecra/frametimes.py --last 1345 work/results/z32/T1024A1.LOG work/results/q3z34/1024*.LOG
python3 -I tools/tecra/frametimes.py --last 1345 work/results/z32/T640A1.LOG work/results/q3z34/640*.LOG
python3 -I tools/tecra/q3/impact.py --lag 0 work/results/q3/q35-persp.tridgl work/results/q3z34/1024*.LOG
```
