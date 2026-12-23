# Plan: tekstury w poprzek ekranu (`texstrip`)

23.12.2026 · etapy 0–4 zrobione, w grach 0–3,4%, w pełnoekranowych efektach do 2,6 raza; poziom 1 domyślnie włączony · pomiary wyjściowe w [40](40-potoki-i-szyna.md), punkt 3

**Cel.** Duże trójkąty, których tekstura biegnie w poprzek wierszy ekranu, rysować pionowymi pasami,
żeby pamięć podręczna tekstur nie pobierała ich od nowa w każdym wierszu. W teście syntetycznym
skraca to czas z 21,8–45,4 ms do 11,3–21,2 ms na ekran 1024×768. W grach takich trójkątów jest mało
i zysk wyszedł niewielki, w pokazach efektów duży (etap 4).

## Co już wiemy

| Fakt | Liczby | Pewność |
| --- | --- | --- |
| Zysk na piksel (dwie tekstury, baza 256×256, pas 64 px) | 15°: 10,8 ns, 30°: 19,7, 45°: 21,0, 60°: 26,7, 75°: 30,7, 90°: 41,3 | pewne |
| Koszt pasów tam, gdzie nie pomagają (0°) | 0,86 ms na 15 dodatkowych krawędzi po 768 wierszy, czyli ok. 75 ns na każdy wiersz krawędzi | pewne |
| Granica przy 90° | dwie jednostki: 64 wiersze tekstury na pas mieszczą się, 96 nie; jedna jednostka: 128 się mieści | pewne |
| Granica przy 45° | niższa: pas 32 px (23 wiersze) 15,8 ms, 64 px (45 wierszy) 20,1 ms, 96 px 25,7 ms | pewne |
| Kolor | 0° i 90° bez różnic, inne kąty do 2/31 na szumie | pewne |
| Bufor Z z pasami | jedna tekstura: bez zmian; dwie: pojedyncze piksele, do 0,04% ekranu (etap 0) | pewne |
| Perspektywa | pasy działają, zysk w etapie 0 | pewne |
| Mieszanie, wąskie trójkąty | zmierzone w etapie 1 | pewne |

Szacunek progu opłacalności: przy ok. 20 ns na piksel 2% klatki 40 ms (0,8 ms) to 40 tys. pikseli,
czyli średnio 5% ekranu 1024×768 pokryte takimi trójkątami.

Dwa powody, dla których gra może dać mniej niż test: ściany mają zwykle teksturę ustawioną prosto,
a na oddalonej podłodze poziom mipmapy wybiera większy gradient (w głąb), więc krok w poziomie jest
mniejszy niż 1 teksel na piksel.

## Etap 0. Czy pasy nie psują bufora Z (zrobione 22.12.2026)

**Wynik.** Przy jednej teksturze pasy nie zmieniają bufora Z ani o bit. Przy dwóch teksturach
pojedyncze piksele dostają złe Z, bo układ ma tam usterkę, którą widać też bez pasów. Pasy ją nasilają.

Pytanie było takie: jeśli nożyczki zmieniają Z, to drugi przebieg po tej samej geometrii, rysowany bez
pasów z testem EQUAL albo LEQUAL, zostawi dziury. Tak rysują się światła dynamiczne w Quake 3
([09](09-wydajnosc-opengl-16bpp.md)). `TEXCACHE` rysuje siedem scen 1024×768 (ściana, podłogi, sufit,
płaszczyzna bez perspektywy, dwie sceny po 160 losowych trójkątów), z pasami i bez, a potem drugi przebieg bez pasów.

| Stan | Piksele z innym Z niż wzorzec | Dziury przy LEQUAL | Niezdane EQUAL |
| --- | ---: | ---: | ---: |
| jedna tekstura, pasy 64 i 32 px, wszystkie sceny | 0 | 0 | 0 |
| dwie tekstury, duże powierzchnie, powtórka bez pasów | 0–13 | 0–8 | 0–115 |
| dwie tekstury, duże powierzchnie, pasy 64 px | 0–157 | 0–79 | 0–254 |
| dwie tekstury, duże powierzchnie, pasy 32 px | 0–436 | 0–211 | 0–442 |
| dwie tekstury, losowe trójkąty, powtórka bez pasów | 564–647 | 115–152 | 940–953 |
| dwie tekstury, losowe trójkąty, pasy 64 px | 560–589 | 137–177 | 889–910 |

Usterka układu przy dwóch teksturach:

- Piksel dostaje Z przesunięte o jeden krok w poziomie, czyli prawdopodobnie Z sąsiada (pewne co do wielkości).
- Występuje tylko przy włączonym teście Z z teksturowaniem. Bez tekstur i z funkcją „zawsze” błędów
  nie ma (pewne). Za każdym razem trafia w inne piksele, więc to wyścig z pobieraniem tekstury (prawdopodobne).
- Na płaszczyźnie bez pasów 0–2 piksele na ekran, na siatce czworokątów 64 px 0–5, na siatce 32 px
  15–31. Z pasami 64 px 11–300 zależnie od kąta i skali, czyli do 0,04% ekranu.
- Ile takich pikseli mają dziś klatki Quake 3, nie zmierzono.

**Co z tego wynika.** Kryterium planu (Z identyczne) spełnia tylko jedna tekstura. Dlatego opcja ma dwa
poziomy: `texstrip=1` tylko dla jednej tekstury, `texstrip=2` także dla dwóch. Świat Quake 3 to dwie
tekstury, więc tam potrzebny jest poziom 2 i osobna ocena obrazu. Kolor różni się jak dotąd o najwyżej 2/31.
To pomiary z Z16. Przy Z24S8 lewa i prawa krawędź nożyczek też nie zmieniają Z: 0 pikseli na 800 losowych
trójkątach bez tekstury ([42](42-opengl-32bpp.md), sekcja 5).

Zysk przy perspektywie i jednej teksturze, pasy 64 px: ściana 18,8 → 11,6 ms, sufit 7,9 → 4,5 ms, pochylona
podłoga 6,7 → 4,1 ms, zwykła podłoga 5,4 → 5,0 ms, losowe trójkąty 39,8 → 35,0 i 33,2 → 31,3 ms.

Grupy `TEXCACHE`: `z` dwie tekstury, `u` jedna (24 s), `y` stany, `x` kąty i skale, `v` siatki (11 s).
Wyniki lokalne `work/results/pipe/tex[zuyxv]1.txt`.

## Etap 1. Reguła wyboru (zrobione 22.12.2026)

`TEXCACHE` `g`, `h` i `i`: 310 przypadków (kąt co 7,5° i 105–180°, skala 0,1–1,4 teksela na piksel,
pas 16–96 px, jedna i dwie tekstury, szerokość trójkąta 96–1024 px, tekstury 64–256, mieszanie). Czas w ns na
piksel, dwie tekstury 256×256, 1 teksel na piksel, szerokość 1024 px:

| Kąt | bez pasów | pas 32 | pas 48 | pas 64 | pas 96 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0° | **13,7** | 17,9 | 16,3 | 15,1 | 14,6 |
| 15° | 27,9 | 20,3 | 18,4 | 16,9 | **16,4** |
| 30° | 38,2 | 20,7 | 18,9 | **18,7** | 28,4 |
| 45° | 46,6 | **20,1** | 21,1 | 25,5 | 32,5 |
| 60° | 53,8 | **19,2** | 23,4 | 27,0 | 44,6 |
| 75° | 57,8 | **18,3** | 21,2 | 27,1 | 53,2 |
| 90° | 55,7 | 17,4 | 15,7 | **14,4** | 52,0 |

Reguła (`gl/texstrip.h`), pewna w zakresie pomiaru:

- **Wielkość sterująca:** wiersze tekstury przecinane przez jeden wiersz ekranu, czyli szerokość × |∂v/∂x| w
  tekselach poziomu mipmapy, z którego układ próbkuje. Straty zaczynają się od ok. 50 wierszy przy dwóch
  teksturach i ok. 110 przy jednej, a od ok. 200 układ pobiera prawie wszystko od nowa.
- **Szerokość pasa:** największa z 64, 48, 32, 24 i 16 px, przy której pas przecina najwyżej 34 wiersze
  (jedna tekstura: 36), a blisko 90° 64 wiersze.
- **Najmniejszy trójkąt:** szerokość 96 px, pole 4096 px przy dwóch teksturach i 32 768 px przy jednej (etap 4). Zysk musi pokryć 1,2 µs na każdy dodatkowy pas.
- **Bez pasów:** tekstura mieszcząca się w pamięci podręcznej (do 1024 tekseli przy dwóch, 2048 przy jednej) i trójkąty
  o kącie bliskim 0°.

Średnio po wszystkich przypadkach: 28,0 ns bez pasów, 14,3 z regułą, 14,1 przy najlepszym możliwym wyborze.
W jednym reguła szkodzi (45°, tekstura 64×64, jedna jednostka: 16,3 → 18,5 ns). Mieszanie
zyskuje tak samo (45°: 48,8 → 21,1 ns).

Test na Macu, bez Tecry: `tools/tecra/tests/texstrip.c` (200 tys. losowych trójkątów: pasy rozłączne i bez luk,
oraz porównanie reguły z pomiarem).

## Etap 2. Licznik w grach (zrobione 22.12.2026)

`coverage=4` w ICD liczy dla każdego trójkąta regułę z etapu 1 i zapisuje do logu na klatkę, osobno dla jednej i dwóch
tekstur: trójkąty, pasy, pole i przewidywany zysk. Zestawienie robi `tools/tecra/glcoverage.py` (do 2048
klatek). Pole jest sprzed testu Z.

| Przebieg | Jedna tekstura | Dwie tekstury |
| --- | ---: | ---: |
| Quake 3 `demo001` 1024×768, `r_picmip 1` | 0,04% klatki | 0,69 ms, 2,1% |
| Quake 3 `demo001` 1024×768, `r_picmip 0` | 0,39 ms, 1,1% | 1,75 ms, 4,9% |
| Serious Sam 640×480 (pierwsze 2048 klatek) | 0,75 ms, 3,7% | 0,2% |
| Quake 2 1024×768 | 0,05 ms, 0,1% | 0 |
| Opposing Force 640×480 (pierwsze 2048 klatek) | 0 | 0,08 ms, 0,2% |

Próg 2% przekroczony w Quake 3 i Serious Samie, więc etap 3 został zrobiony. Half-Life: Uplink pominięty, bo na
Tecrze nie ma nagranego dema.

## Etap 3. Opcja `texstrip` w ICD (zrobione 22.12.2026)

`TRIDGL.INI`: 0 wyłączona, 1 (domyślnie od 23.12.2026) tylko trójkąty z jedną teksturą, 2 także z dwiema. Kod: `ts_emit` w
`gl/hwtri.c`, reguła w `gl/texstrip.h`.

- Ten sam trójkąt idzie raz na pas, zmienia się tylko 0x2C84. Pasy leżą na wspólnej siatce ekranu, są obcięte do
  nożyczek programu i rozłączne, więc każdy piksel rysuje się raz, także przy mieszaniu.
- Trójkąty mniejsze niż próg pola odpadają na jednym porównaniu całkowitym. Tekstury mieszczące się w pamięci podręcznej
  wyłączają pasy już przy zmianie stanu.
- Bez pasów zostają: przesunięcie Z (`glPolygonOffset`), siatka i punkty oraz grupy `frontsort`.
- Log na koniec kontekstu: liczba trójkątów, pasów, pole i przewidywany zysk.

## Etap 4. Wynik (22–23.12.2026)

Pełny ekran, `dither=0`, `flip=1`, `lazyfinish=1`, przebiegi z opcją i bez na przemian:

| Gra | bez pasów | z pasami | Zysk |
| --- | ---: | ---: | ---: |
| Quake 3 1024×768, `r_picmip 1` | 33,66 ms, 29,7 fps | 33,37 ms, 30,0 fps (`2`) | 0,9% |
| Quake 3 1024×768, `r_picmip 0` | 35,95 ms, 27,8 fps | 34,74 ms, 28,8 fps (`2`) | 3,4% |
| Quake 3 1024×768, `texstrip=1` | jak wyżej | bez różnicy | 0 |
| Quake 3 640×480, `r_picmip` 0 i 1 | 56,4 i 60,6 fps | 56,4 i 60,6 fps (`2`) | 0 |
| Serious Sam 640×480 | 19,87 ms, 50,3 fps | 19,41 ms, 51,5 fps (`1`); 19,56 ms (`2`) | 2,3%; 1,5% |
| GLExcess 1024×768, scena 11 | 12 fps (minimum 9) | 31 fps (minimum 24) (`1` i `2`) | 2,6 raza |
| GLExcess, scena 12 | 26 fps | 33 fps (`1` i `2`) | 27% |
| GLExcess, scena 1 | 28 fps | 33 fps (`1` i `2`) | 18% |
| GLExcess, wszystkie 12 scen | 1161 XSMarks | 1221 XSMarks (`2`) | 5% |
| Quake 2 1024×768 | 29,3 fps | 29,3 fps (`1`) | 0 |
| Opposing Force 640×480 | 22,9 i 23,5 fps | 23,4 i 23,5 fps (`1`) | w rozrzucie |

- **Warunki:** wiersze 640×480 Quake 3, Quake 2, Opposing Force i drugi przebieg każdej wersji w Serious Samie zmierzono, gdy sterta AGP
  nie wydawała pamięci ([10](10-przekazanie.md)), jednakowo z pasami i bez.
- **Serious Sam:** zysk nie pochodzi z rozgrywki. Daje go jeden nieruchomy ekran intra (296 klatek, dwa trójkąty na 60% obrazu,
  po 5,2 ms). W pozostałych z 2048 zliczonych klatek przewidywany zysk to najwyżej ok. 0,2 ms. W 1024×768 nie zmierzono, bo gra mimo zmiany ustawień
  startuje w 640×480.
- **GLExcess:** sceny 1, 11 i 12 zmierzone dwa razy (pełny przebieg i powtórka), w tabeli powtórka. Poziomy 1 i 2 dają to samo.
  Scena 7: 16 → 17 fps. W pozostałych ośmiu (jeden przebieg) różnica najwyżej 1 fps. Obrazy: niżej.
- **Rozkład w Quake 3 `r_picmip 0`:** najlepsze odcinki po 40 klatek zyskują 8–10% (33,7 → 37,3 fps), najgorsze tracą ok. 1%.
- **Najwolniejsze klatki:** Quake 3 `r_picmip 0` p95 55,9 → 54,0 ms, przy `r_picmip 1` bez zmian (52,1 i 52,4 ms).
- **Koszt procesora, poziom 2 w 1024×768:** ok. 0,2 ms na klatkę (`nokick=1`, `listkb=32`: 15,35 i 15,63 → 15,64 i 15,80 ms), czyli ponad założone 0,1 ms.
  Tani test wstępny (`ts_quick`) zostawia pełnej regule 43 ze 124 dużych trójkątów na klatkę. Przy domyślnym
  `listkb` ten tryb zawyża koszt, bo prawie każdy pas zaczyna nową listę z pełnym stanem.
- **Obraz w Quake 3:** 20 pełnych klatek 1024×768, po dwa przebiegi z pasami i bez. Szum między przebiegami bez pasów 0–90
  pikseli na klatkę, z pasami 0–66. Stałe różnice od pasów: 5–5382 pikseli (do 0,7% klatki), prawie wszystkie o jeden
  poziom RGB565 (do 8/255), pojedyncze na krawędziach do 90/255. Dziur w światłach i szwów między pasami nie ma.
- **Obraz przy obróconych teksturach** (`GLBENCH t`, siedem ekranów 640×480: obrót 45° i 90°, cztery warstwy ONE/ONE, osiem warstw z alfą,
  tunel z drugim przebiegiem EQUAL, filtr NEAREST, DST_COLOR): suma kontrolna Z identyczna, kolor inny w 0–1,1% pikseli,
  prawie zawsze o jeden poziom RGB565 (39 pikseli więcej, najwyżej 25/255). Powtórki są identyczne co do bajta. Czas ekranu krótszy 1,1–3,2 raza.
- **Obraz w GLExcess:** po 11–12 klatek ze scen 7, 11 i 12 z `texstrip=1` i bez. Animacja idzie według zegara, więc piksel w piksel dają się porównać
  tylko początki scen: trzy klatki są identyczne. W reszcie nie widać szwów, a różnice kolumn na siatce pasów są takie jak bez pasów.
- **Koszt poziomu 1 w Quake 3 640×480** (po cztery przebiegi): pierwsza wersja +0,18 ms na klatkę. Po podniesieniu progu dla jednej
  tekstury do 32 768 px i odłożeniu przygotowań do pierwszego dużego trójkąta 16,33 → 16,30 ms, czyli bez kosztu. GLExcess zachował cały zysk, a
  tunel w `GLBENCH t` skrócił się o 9% zamiast 25%.
- **`GLBENCH`, pozostałe obrazy:** 36 z `texstrip=0` i `2` porównane ze sterownikiem sprzed zmian: 32 identyczne. Cztery sceny z dwiema teksturami i testem Z
  różnią się w 21–44 pikselach przy `0` i 22–48 przy `2`, czyli tyle, ile dwa przebiegi bez pasów (usterka Z z etapu 0).
- **Wersja końcowa w Quake 3 1024×768** (`texstrip` 0 / 1 / 2): `r_picmip 1` 33,66 / 33,67 / 33,38 ms (po dwa przebiegi, 29,7 / 29,7 / 30,0 fps),
  `r_picmip 0` 35,93 / 35,93 / 34,77 ms (po jednym, 27,9 / 27,8 / 28,8 fps). Poziom 1 nic nie zmienia, poziom 2 daje 0,9% i 3,2%.
- **Wgrany sterownik (23.12.2026, `texstrip=1` domyślnie, bez wpisu w `TRIDGL.INI`):** obrazy `GLBENCH t` identyczne z wersją
  sprawdzoną wcześniej, suma Z taka sama jak z `texstrip=0`, czas 1,1–3,2 raza krótszy; Quake 3 640×480 61,5 fps; GLExcess
  scena 11: średnio 30 fps (minimum 23).

**Ocena.** Pasy opłacają się tam, gdzie obraz wypełnia obrócona tekstura w pełnej rozdzielczości: efekty pełnoekranowe,
obracane tła i ekrany tytułowe (pewne, GLExcess i intro Serious Sama), prawdopodobnie też gry z przechyłem kamery, np. symulatory lotu
(niesprawdzone). W strzelankach, gdzie ściany mają tekstury ustawione prosto, zysk to 0–3,4%. Do efektów wystarcza poziom 1,
który nie zmienia bufora Z. Poziom 2 pomaga tylko w Quake 3, głównie z `r_picmip 0`. Poziom 1 jest domyślnie
włączony (decyzja użytkownika z 23.12.2026).

## Droga zapasowa

Transponowana kopia tekstury z zamianą u i v. Działa tylko blisko 90°, zajmuje drugie tyle pamięci karty
i komplikuje podmianę tekstur, ale nie dokłada krawędzi ani słów listy. Warto ją sprawdzić, gdy obraz z
`texstrip=2` okaże się nie do przyjęcia, a etap 2 pokaże dużo pola blisko 90°.

Poza zakresem: Direct3D (listy składa oryginalny HAL).
