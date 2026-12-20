# Kontynuacja komend trójkątów w ICD CyberBlade XP

19.12.2026 · Tecra 8200 · 1023:9910 rev. 63h · Win98 SE · HAL 6046 new

**Decyzja po pomiarach.** Zachować `cmdreuse=1` jako opcję eksperymentalną.
Strumień geometrii jest krótszy. GLBENCH i Quake III w 640×480
oraz 1024×768 nie wykazały powtarzalnego przyspieszenia.
Domyślna wartość pozostaje równa 0.

## Plan i wykonanie

| Etap | Kryterium | Wynik |
| --- | --- | --- |
| 1. Emisja w ICD | Tylko identyczne polecenia w ciągłym odcinku. Bez odczytów AGP | Wdrożone w zwykłej ścieżce trójkątów |
| 2. Diagnostyka odrzucenia | Uwzględnić stare RHW po odrzuceniu. Sprawdzić na próbach z [30](30-tnl-pamiec-komendy-i-odrzucanie.md) | Analiza lokalna 251 migawek |
| 3. Zgodność | Test granic list na hoście oraz porównanie koloru i Z na karcie | Dwie pary po 11 scen zgodne |
| 4. Koszt | Policzyć słowa i zmierzyć czas bez odczytu obrazu | Brak podstaw do domyślnego włączenia |
| 5. Ewentualna promocja | Powtarzalny zysk w aplikacjach, dodatkowe próby po zmianie kontekstu i właściciela GPU | Odłożone |

## Zasada działania

W sekcji `[gl]` pliku `C:\TRIDTEST\TRIDGL.INI` ustawienie
`cmdreuse=1` włącza opcję przy następnym załadowaniu nowej DLL.
Usunięcie wpisu lub 0 przywraca pełne nagłówki. Wymaga ICD z tą zmianą.

[hwtri.c](../gl/hwtri.c) nadal rezerwuje miejsce na pełny nagłówek.
[tricmd.h](../gl/tricmd.h) pamięta w RAM koniec poprzedniego zapisu,
numer odcinka i całe słowo komendy. Zgodność wszystkich trzech pozwala
zacząć od X. Dla górnego bajtu X równego 7Fh lub FFh nagłówek pozostaje
jawny, żeby pierwsze słowo nie przypominało polecenia. Położenie koloru
płaskiego i poprawki Z liczymy od początku danych.

Początek nowego bufora wierzchołków i emisja stanu zrywają serię.
Rezerwacja może wcześniej opróżnić listę, dlatego decyzja zapada po niej.
Nowa lista i zmiana właściciela wymuszają stan. Dodatkowe pakiety,
np. czyszczenie, zmieniają pozycję zapisu. Sortowanie, kolejka tła,
linie, punkty i specjalne emitery obciętych wielokątów zachowują własne
nagłówki. Nie włączamy 7FDx ani nowych możliwości Direct3D.

`vreuse` wybiera liczbę nowych punktów. `cmdreuse` pomija tylko
powtórzenie komendy, także przy wyłączonym `vreuse`. Przy zamknięciu
kontekstu log podaje pominięcia dla trzech punktów (`full`) i jednego
(`single`). `saved_dw` jest ich sumą. Każde pominięcie oszczędza 4 B
przed wyrównaniem. Zmiana liczby list może zmienić też liczbę zapisów
stanu i NOP, więc licznik nie mierzy ruchu na magistrali.

## Diagnostyka

`vbtrace.py --setup` dekoduje istniejące migawki z prób VBTRACE.
Dla sygnału odrzucenia w 2A28h i 2A68h pokazuje, czy zachowały się
RHW oraz 2A88h–2A9Ch. W pozostałych przypadkach podaje RHW oraz
przyrosty z 2A90h, 2A98h i 2A94h. Zakres interpretacji określają
geometrie z dokumentu 30. W zbiorze 251 próbek wykryto 38 możliwych
odrzuceń. Cztery puste obrazy z maską koloru i testem alfa zostały
prawidłowo rozdzielone od tych przypadków.

To narzędzie do analizy po pomiarze. ICD nie synchronizuje GPU dla
każdego trójkąta. Sam odczyt przyrostów nie pozwala zastąpić macierzy
ani oświetlenia Mesy.

## Sprawdzenie na Tecrze

Prywatny katalog `C:\TRIDTEST\CR31` zawiera GLBENCH.EXE, TRIDGL.DLL
i osobne INI oraz LOG. Wersja testowa ma `TGL_DIR` skierowane na ten
katalog. Log potwierdza jej załadowanie. Po próbach w prywatnym INI
przywrócono `cmdreuse=0`. Zainstalowana DLL i jej INI pozostały bez zmian.

[GLBENCH jk](../tools/tecra/bench/glbench.c) liczy po rozgrzewce
oddzielne sumy FNV-1a z RGBA8 i Z16 odczytanych z tylnego bufora
640×480. Do zestawu dziewięciu scen dochodzą serie wymian 3800h,
4600h, 7000h oraz wariant GL_FLAT z GL_POLYGON_OFFSET_FILL.
Sumy dotyczą jednej klatki na scenę. Weryfikacja nie obejmuje
wszystkich klatek ani wszystkich formatów obrazu.

| Ustawienia | Zgodne sceny RGBA i Z | Pominięte pełne / pojedyncze | Uruchomienia list 0 → 1 |
| --- | ---: | ---: | ---: |
| Domyślne, poza cmdreuse | 11/11 | 31 768 / 24 | 136 → 135 |
| lazy=0, listkb=1, vreuse=0 | 11/11 | 56 254 / 0 | 7915 → 7615 |

Dodatkowo GLBENCH z katalogu nadrzędnego na dotychczasowym ICD
systemowym (BASE31) dał te same sumy dla wszystkich 11 scen co OFF31
i ON31. W ośmiu uruchomieniach prywatnej DLL licznik przekroczeń
limitu GPU pozostał zerowy.

**Czas.** Osobne `GLBENCH 3`, po 90 klatek na scenę, w kolejności
1, 0, 0, 1. Średnie z dwóch przebiegów każdego wariantu w µs na klatkę.
q3 i q3pass to sceny syntetyczne GLBENCH.

| Scena | 0 | 1 | Zmiana czasu |
| --- | ---: | ---: | ---: |
| imm | 6987,0 | 6935,1 | −0,74% |
| arrays | 6665,4 | 6668,3 | +0,04% |
| elts | 6557,0 | 6554,2 | −0,04% |
| tiny | 4454,1 | 4452,6 | −0,03% |
| tex | 6677,9 | 6675,9 | −0,03% |
| q3 | 12311,4 | 12309,1 | −0,02% |
| q3pass | 16694,0 | 16685,4 | −0,05% |

Suma czasów klatki dziewięciu scen, łącznie z clear i culled,
wyniosła 67,63 ms przy 0 oraz 67,56 ms przy 1 (−0,10%).
W dwóch przebiegach z opcją pominięto 722 269 i 722 296 nagłówków,
około 2,76 MiB na przebieg. Wszystkie pominięcia w tej serii dotyczyły
pełnych trójek.

## Quake III Arena Demo 1.11

Na tej samej Tecrze uruchomiono `timedemo 1` i `demo demo001` z kopii
gry w `C:\TRIDTEST\CR31`. Oba ustawienia korzystają z tej samej prywatnej
DLL (kompilacja 19.12 o 20:29:46). Gra raportuje CyberBlade XP (tridgl),
kolor 16 bitów i Z16. Pełny ekran, `r_mode` 3 i 6, `r_picmip 1`,
`GL_LINEAR_MIPMAP_NEAREST`, `r_vertexLight 0`, `r_dynamiclight 1`.
W INI stałe `flip=1`, `lazyfinish=0`, `dither=0`, `log=1` i `frametimes=1`.
Każda próba to osobny proces. Kolejność w każdej rozdzielczości
to A1, B1, B2, A2, gdzie A oznacza `cmdreuse=0`, a B `cmdreuse=1`.

FPS podaje konsola gry dla 1346 klatek. Suma czasów i percentyle
obejmują ostatnie 1345 odstępów między wywołaniami SwapBuffers.
Liczniki pominiętych nagłówków i uruchomień list obejmują cały proces.
Ostatnia kolumna podaje średni czas dla tych samych 68 pozycji w demie
wybranych według najdłuższych odstępów w A1 danej rozdzielczości.

| Próba | FPS | Suma [s] | p95 / p99 [ms] | Pominięcia | Listy | 5% z A1 [ms] |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 640×480 A1 | 51,0 | 26,38 | 27,4 / 36,4 | 0 | 13 707 | 32,22 |
| 640×480 B1 | 50,9 | 26,42 | 27,5 / 35,6 | 741 890 | 13 490 | 32,20 |
| 640×480 B2 | 51,1 | 26,36 | 27,5 / 35,5 | 741 946 | 13 535 | 32,11 |
| 640×480 A2 | 50,9 | 26,48 | 27,4 / 36,0 | 0 | 14 221 | 32,23 |
| 1024×768 A1 | 25,3 | 53,31 | 58,6 / 80,5 | 0 | 6455 | 72,05 |
| 1024×768 B1 | 25,2 | 53,32 | 58,8 / 80,7 | 745 094 | 6454 | 72,00 |
| 1024×768 B2 | 25,2 | 53,36 | 58,7 / 80,7 | 745 131 | 6515 | 72,08 |
| 1024×768 A2 | 25,3 | 53,30 | 58,9 / 80,5 | 0 | 6465 | 72,06 |

W 640×480 średnia z odczytów gry wzrosła z 50,95 do 51,00 FPS.
Po włączeniu opcji suma czasów wzrosła o 38 ms w pierwszej parze
i spadła o 121 ms w drugiej. p99 spadł w obu parach, ale p95 lekko
wzrósł. W najcięższych 5% klatek z A1 różnica średnich to 0,07 ms.

W 1024×768 gra pokazała 25,3 FPS przy 0 i 25,2 przy 1 w obu parach.
Zaokrąglenie FPS uwypukla różnicę. Średnia suma odstępów wzrosła
z 53,306 do 53,337 s (+0,06%). Dla 68 najcięższych klatek A1 średnie
wyniosły 72,05 i 72,04 ms. Pominięcie ok. 2,84 MiB nagłówków na proces
nie zmniejszyło średniej liczby uruchomień list (6460 → 6484,5).

Profil całego procesu (1378 odstępów wraz z rozruchem) pokazuje,
że w 1024×768 czekanie na GPU w `glFinish` nadal zajmuje 13,0–13,4 ms
na klatkę wobec 1,8–1,9 ms w 640×480. Czekanie na poprzednią listę
(`kickwait`) rośnie z 2,5–2,6 do 10,6–11,0 ms. Warto dalej badać koszt
rysowania nakładających się warstw. Ten pomiar nie rozdziela kosztów
poszczególnych efektów. W żadnej próbie nie przekroczono limitu GPU.
Zgodność obrazu sprawdzano osobno w GLBENCH. W grze mierzono czas.

## Odtworzenie na hoście

```sh
make -C gl
make -C tools/tecra/bench check
cc -std=c99 -O2 tools/tecra/tests/tricmd.c -o /tmp/tricmd && /tmp/tricmd
python3 -I tools/tecra/tests/glcommands.py work/results/cmd31/{OFF31,ON31}.TXT
python3 -I tools/tecra/tests/glcommands.py work/results/cmd31/{BASE31,ON31}.TXT
python3 -I tools/tecra/tests/glcommands.py work/results/cmd31/{S31OFF,S31ON}.TXT
python3 -I tools/tecra/frametimes.py --last 1345 work/results/cmd31/Q640{A1,B1,B2,A2}.LOG
python3 -I tools/tecra/frametimes.py --last 1345 work/results/cmd31/Q1024{A1,B1,B2,A2}.LOG
python3 -I tools/tecra/vbtrace.py --setup work/results/tnl/1219/KN19A.TXT
```

Dane lokalne w `work/results/cmd31`. Pliki `Q*.qcon` zawierają wynik gry,
a `Q*.LOG` narastający log ICD. Dla każdej próby brać ostatni proces.
Log zbiorczy GLBENCH w `S31OFF.LOG`.
Pomiary czasu w B311, A311, A312, B312. Zwykła wersja ICD po kompilacji
znajduje się w `gl/build/tridgl.dll`.
