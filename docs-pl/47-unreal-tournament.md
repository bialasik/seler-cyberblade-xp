# Unreal Tournament: kwadrat wokół celownika, ramka przy krawędzi ekranu i wolne intro

27.12.2026 · Tecra 8200 · 1023:9910 rew. 63h · Windows 98 SE · HAL `new` + oryginał 6.50.6046 · [wersja angielska](../docs/47-unreal-tournament.md)

**Stan:** wszystkie trzy błędy poprawione i sprawdzone na Tecrze: `[new] blendfix`, `[new] edgefix` i `[new] nopagelock`, domyślnie włączone. Oba błędy obrazu
i blokowanie stron ma też oryginalny sterownik. Poprawki działają w każdej grze i nie rozpoznają programu.

Gra: Unreal Tournament, wersja 400, `D3DDrv.dll` (Direct3D 7), 16 bitów.

## 1. Kwadrat wokół celownika (`blendfix`)

**Objaw.** W ciemnych miejscach widać wokół celownika prostokąt 64×64, o stopień koloru ciemniejszy od tła.

**Przyczyna (pewne, `BLENDTST.EXE`).** Celownik to tekstura z czarnym tłem, rysowana ze współczynnikami ONE i INVSRCCOLOR: wynik = źródło + tło × (1 − źródło).
Czarne źródło ma zostawić tło bez zmian. Układ mnoży je jednak przez 255/256 zamiast przez 1 i ucina ułamek, więc najciemniejsze stopnie (1–3 w czerwonym i
niebieskim, 1–15 w zielonym) tracą po jednym. Prostokąt tekstury robi się widoczny.

**Poprawka.** Para INVDESTCOLOR i ONE daje ten sam rachunek (źródło × (1 − tło) + tło), a tło mnoży dokładnie przez 1:

| | ONE / INVSRCCOLOR | INVDESTCOLOR / ONE |
|---|---|---|
| Czarne źródło zmienia tło | tak, najciemniejsze stopnie | nie |
| Białe źródło | dobrze | dobrze |
| Osiem warstw na cały ekran 640×480 | 13,3 ms | 13,6 ms |

`dp2_blend` (`hal/dp2.c`, `DP2_SCREEN`) zamienia parę w kopii poleceń tylko dla rysowania z tą parą. Zanim gra zmieni albo odczyta ten stan, wracają jej
współczynniki. Ten sam błąd mają w ciemnych miejscach światła i wybuchy rysowane tą parą.

Nasz OpenGL i Glide używają tego samego kodu współczynnika, więc mają ten sam błąd zaokrąglenia. Tam nie jest poprawiony.

## 2. Ramka 1 piksela u góry i z lewej (`edgefix`)

**Objaw.** Pierwszy wiersz i pierwsza kolumna obrazu nie są rysowane i zostają w nich resztki starych klatek.

**Przyczyna (pewne: klatka zapisana z gry i `EDGETST.EXE`).**

- Gra sama przycina ściany do ekranu i zaczyna je w x = 0,000061–0,000092 i y = 0,000031–0,000061 zamiast w 0.
- Układ nie zaokrągla współrzędnych do ułamków piksela. Krawędź w 0 albo przed nim zakrywa piksel 0, a w 0,000001 już nie. Tak samo jest przy każdym
  pikselu ekranu i przy każdej krawędzi.
- Karty z tej epoki zaokrąglały współrzędne do 1/16–1/256 piksela (prawdopodobne, z dokumentacji Direct3D i pamięci, nie z pomiaru), więc u nich takie wartości trafiały w 0.
- Wewnątrz obrazu nic nie widać, bo sąsiednie trójkąty mają wspólne wierzchołki. Prawa i dolna krawędź nie mają kłopotu, bo za nimi nie ma pikseli.

**Poprawka.** `dp2_edge` (`hal/dp2.c`) zamienia na 0 współrzędne x i y trójkątów większe od 0 o mniej niż 1/512 piksela. Wierzchołki zmienia na miejscu, a gdy leżą
w zwykłej pamięci gry, oryginał dostaje kopię.

| `EDGETST`, prostokąt na cały ekran od | Wiersz 0 bez opcji | Wiersz 0 z opcją |
|---|---|---|
| −0,5 i 0 | 640 z 640 | 640 z 640 |
| 0,000001 i 0,00005 | 0 z 640 | 640 z 640 |
| 1/256 i więcej | 0 z 640 | 0 z 640 |

**Koszt.** Każdy wierzchołek i tak przegląda opcja `guard`. Jedno wspólne sito dla obu opcji jest tańsze niż dawne sprawdzanie samego zakresu: 7,3 zamiast 9,4 ns na
wierzchołek (1000 wierzchołków, pomiar na Tecrze). Dokładnie liczone są tylko wywołania, w których coś w sicie zostało.

**Ograniczenie.** Poprawka zna tylko krawędź w 0. Widok zaczynający się w środku ekranu (podzielony ekran, pomniejszony obraz) może mieć tę samą szparę.

## 3. Wolne intro (`nopagelock`)

**Objaw.** Między 2. a 10. sekundą intra po wczytaniu gra ma 4–10 klatek na sekundę, a najdłuższa klatka trwa 338 ms.

**Przyczyna (pewne: profil procesora, kod `DDRAW.DLL` i pomiar).**

- W tym fragmencie gra wgrywa przez `Blt` 40–100 tekstur na klatkę. Sam HAL zużywa na to ok. 20 ms, reszta czasu ginie poza nim.
- Próbki z `EIPPROF.EXE` (opcja `-r` w `eipmap.py`, surowe próbki ze stosem) wskazały jedno miejsce w `DDRAW.DLL` 4.08.01.0881. Przed każdym `Blt` i `BltFast` z
  pamięci systemowej DirectDraw prosi swój sterownik VxD o zablokowanie stron tej pamięci, a po nim o odblokowanie.
- Robi to, gdy karta nie zgłasza `DDCAPS2_NOPAGELOCKREQUIRED` (0x800 w `ddCaps.dwCaps2`). Oryginalny sterownik tego nie zgłasza.
- Blokada jest potrzebna kartom, które same czytają pamięć systemową po adresach fizycznych. Tu zawsze kopiuje procesor: w całym oryginalnym HAL-u nie ma
  miejsca, które czytałoby tablicę zablokowanych stron. Pole obok (`fpPhysicalVidMem`) czyta on tylko dla tekstur w AGP, gdzie znaczy co innego.

**Koszt samej blokady (`PAGELOCK.EXE`, pulpit 1024×768×16, µs na jedno `Blt` z pamięci systemowej do karty):**

| Rozmiar | Z blokadą | Bez blokady | Różnica |
|---|---|---|---|
| 16×16 | 131 | 6 | 125 |
| 32×32 | 139 | 14 | 124 |
| 64×64 | 181 | 48 | 133 |
| 128×128 | 332 | 203 | 129 |
| 256×256 | 1035 | 790 | 244 |

Treść po kopiowaniu zgadza się w obu przypadkach. W Unreal Tournament jedno wywołanie kosztuje ok. 2 ms, czyli dużo więcej niż w tym teście. Dlaczego, nie
sprawdzałem.

**Intro, gra w oknie 800×600×16, 40 s:**

| Czas po wczytaniu | Z blokadą | Najdłuższa klatka | Bez blokady | Najdłuższa klatka | Tekstur na klatkę |
|---|---|---|---|---|---|
| 0–2 s | 19,3 fps | 78 ms | 41,0 fps | 35 ms | 27 |
| 2–4 s | 10,1 fps | 118 ms | 27,9 fps | 42 ms | 44 |
| 4–6 s | 6,9 fps | 172 ms | 24,6 fps | 47 ms | 63 |
| 6–8 s | 3,8 fps | 338 ms | 19,0 fps | 65 ms | 104 |
| 8–10 s | 4,2 fps | 303 ms | 21,2 fps | 52 ms | 83 |
| całość (36 s) | 27,1 fps | 338 ms | 34,7 fps | 65 ms | |

To pomiar z bitem ustawianym przez `PAGELOCK.EXE h`. Gotowa opcja w sterowniku daje to samo: przez 30 s po wczytaniu 26,4 fps z `nopagelock=0` i 35,5 fps z 1, a w
odcinku 6–10 s 4 i 19–21 fps.

Half-Life: 15,3 → 14,9 ms na klatkę, najdłuższa 32 → 24 ms (po jednym przebiegu, średnia w granicach rozrzutu: z gotową opcją 15,1). Carmageddon 2 wgrywa jedną teksturę na klatkę i nie zyskuje.

**Poprawka.** `no_page_lock` (`hal/newhal.c`) dopisuje ten bit przy `CreateSurface`, bo `.drv` kończy opis karty po `DriverInit`, a DirectDraw wypełnia go od nowa po
zmianie trybu. Jawne `PageLock` gry działa jak dotąd.

**Co zostaje.** Gra dalej wgrywa w tym fragmencie do 100 tekstur na klatkę, bo dzieli pamięć karty na stałe pule i scena się w nich nie mieści. Zostaje kopiowanie do
pamięci karty (15 ms na klatkę, granica sprzętu, [33](33-plan-d3d.md)) i praca samej gry.

## 4. Sprawdzone razem (27.12.2026)

| Próba | Wynik |
|---|---|
| Unreal Tournament, okno 800×600 i pełny ekran 640×480 | bez kwadratu i bez ramki |
| Postoje układu na pełnym ekranie (`D3DHANG.EXE`), wszystkie trzy opcje | 0 przez 40 s intra i 40 s meczu |
| 20 obrazów `D3DBENCH` na pełnym ekranie i 20 w oknie | identyczne jak przed zmianami |
| `BLTTEX` z kontrolą obrazu, z `texblt` i bez, strony niezablokowane | 0 błędów |
| 3DMark 2000, sześć testów gier (`blendfix` i `edgefix`) | różnice do 0,3% |
| 3DMark 2000, cały zestaw domyślny ze wszystkimi trzema, `z16=1` | 1689 punktów (v0.2.5: 1693) |
| `W2DTEST` (DirectDraw jak w Tibii 7.6), 40 klatek z kontrolą obrazu | 0 różnic |
| Quake 3 `demo001`, 640×480, pełny ekran | 62,7 fps (v0.2.5: 62,2–62,8) |
| GTA III w mieście (`blendfix` i `edgefix`) | 45,7 ms na klatkę, bez spowolnienia (wcześniej 51,6, ruch na ulicy jest losowy) |
| Need for Speed III (`blendfix` i `edgefix`) | 25,5 ms na klatkę (wcześniej 25,7–26,5) |
| Half-Life | 15,1 ms na klatkę, jak wcześniej |

Niesprawdzone z `nopagelock`: prawdziwe gry DirectDraw bez Direct3D.
