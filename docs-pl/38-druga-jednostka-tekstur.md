# Druga jednostka tekstur w Quake III: z czego składa się koszt

21.12.2026 · Tecra 8200 · CyberBlade XP 9910 · Windows 98 SE · Demo 1.11 · `dither=0`

Punkt wyjścia: [35](35-multitexturing.md). W `demo001` w 1024×768 wyłączenie drugiej
jednostki na świecie skraca klatkę o 2,31 ms, a obu jednostek o 3,92 ms. Pytanie: czy
część tego kosztu da się usunąć bez zmiany obrazu.

**Wniosek.** W grze druga jednostka kosztuje praktycznie stały czas na każdy piksel
świata. Pobieranie map światła nie ma znaczenia: przeniesienie ich do AGP nie zmienia czasu
dema, a najbliższa próbka też go nie zmienia ([35](35-multitexturing.md), wariant 3).
Nie znaleźliśmy sposobu na zmniejszenie kosztu na pikselu bez zmiany obrazu (sekcje 1–3).
Zostaje tylko rysowanie mniejszej liczby pikseli świata, czyli nadpisania (`frontsort`,
`bgdefer`, [09](09-wydajnosc-opengl-16bpp.md)). Przy okazji wyszedł błąd ICD: tekstura
z mipmapami w jednostce 1 była próbkowana o tyle poziomów za nisko, ile gniazd zajmuje
jednostka 0. Przyczyna to znaczenie bitów 0–9 rejestru 0x2D34; poprawione (sekcja 4).

## 1. Stała mapa światła (na hoście)

Pomysł: tam, gdzie mapa światła pod trójkątem ma jeden kolor, rysować jedną jednostką
z TEXTUREFACTOR. To uogólnienie reguły białych prostokątów z [35](35-multitexturing.md).
`demo001` gra na q3dm7 (`...loaded 5823 faces` w logu gry).
[lmconst.py](../tools/tecra/q3/lmconst.py) czyta mapę z pakietu gry, przelicza jasność
jak gra (przesunięcie 2, bo gra zgłasza „hardware w/ 0 overbright bits”) i RGB565 jak
Mesa (obcięcie). Dla każdego trójkąta sprawdza wszystkie teksele, z których filtr
dwuliniowy może czytać.

| q3dm7 | Trójkąty ze stałą mapą | Pole (jednostki świata) |
| --- | ---: | ---: |
| margines 1 teksel | 8 z 15 853 (0,1%) | 0,0% |
| bez marginesu | 656 (4,1%) | 0,5% |

Strona mapy światła ma od 600 do 2370 kolorów RGB565 (mediana 1356), więc
bezstratny format 8-bitowy z paletą też odpada. Pewne dla q3dm7.

## 2. Rozkład kosztu w GLBENCH

Nowe testy `GLBENCH p` P18–P27 ([glbench.c](../tools/tecra/bench/glbench.c)). Okno
640×480, 8 warstw na całe okno, ns na piksel po odjęciu pustej klatki. Dwa przebiegi
każdej wersji zgadzają się co do 0,01–0,05 ns/px. Mapa światła 128×128 bez mipmap
pokrywa okno (powiększenie 5×), tekstura 256×256 1:1. Od tej wersji GLBENCH wgrywa
mapie światła tylko poziom 0, jak gra. Obraz `lm` bez zmian.

| Test | ns/px | Znaczenie |
| --- | ---: | --- |
| `lin1` | 6,90 | jedna tekstura bez Z |
| `lm` | 10,91 | dwie bez Z: druga jednostka +4,01 |
| `lmc` | 10,58 | jak `lm`, stałe UV mapy: z tego 3,68 stałe |
| `lmsame` | 12,02 | ta sama tekstura i UV w obu jednostkach: drożej niż `lm`, jednostki nie korzystają ze wspólnie pobranych tekseli (prawdopodobne) |
| `q31` | 12,11 | jedna tekstura z Z |
| `q3` | 14,91 | dwie z Z: druga jednostka +2,80 |
| `q3c` | 13,22 | stałe UV mapy: stały koszt 1,11, pobieranie mapy 1,69 |
| `q3n` | 14,13 | NEAREST na mapie: −0,78 |
| `q3m10` / `q3m2` | 13,71 / 16,61 | mapa powiększona 10× / 2,5× |
| `q3l8` | 12,99 | mapa L8 (inna treść, 1 B na teksel): +0,88 |

Bez Z druga jednostka to prawie wyłącznie stały koszt, mniej więcej jak drugi
odczyt przy filtrze trójliniowym (`tri1` 12,27). Z Z pobieranie mapy rośnie z ilością
danych. Potwierdził to przypadkiem błędny ICD z sekcji 4: jednostka 1 czytała wtedy
teksturę 256×256 przy powiększeniu 5×, 2,5× i 1,25× i wyszło 15,47, 17,72 i 21,74
ns/px. Przy założeniu, że linie mapy są pobierane od nowa w każdym wierszu ekranu,
wychodzi ok. 70–90 ns na linię 32 B dla jednostki 1 przy ruchu Z. Jednostka 0 płaci
24–30 ns (szacunek, model niesprawdzony). Mapa L8 jest tańsza nawet od stałych UV
w RGB565. Przyczyna nieznana. Mapy Quake 3 są kolorowe, więc nie ma z tego zastosowania.

`lmsw` i `q3sw` (zamienione jednostki) z tych przebiegów nie mierzą tego, co miały:
jednostka 1 próbkowała tam niższy poziom mipmapy (błąd ICD, sekcja 4). Po poprawce obraz
jest dobry, ale zamiana jednostek i tak odpada: w perspektywie jednostka 1 wybiera inne
poziomy niż jednostka 0 (sekcja 4), więc obraz świata by się zmienił.

## 3. Mapy światła w AGP (`agptex=3`)

Diagnostyczne `agptex=3` ([hwtex.c](../gl/hwtex.c)): tekstury z jednym poziomem trafiają
najpierw do AGP, reszta jak dotąd do pamięci karty. Mapa światła nie konkuruje wtedy
z Z i kolorem o lokalną SDRAM. Obrazy 14 testów P10–P27 (`pkr`) są bit w bit identyczne
z `agptex=1`.

| GLBENCH, ns/px | `agptex=1` | `agptex=3` |
| --- | ---: | ---: |
| `q3` | 14,91–14,96 | 14,15 |
| `q3m2` | 16,61 | 14,82 |
| `q3m10` | 13,71 | 13,54 |
| `lm` (bez Z) | 10,91 | 11,45 |

`demo001` w 1024×768, pełny ekran, prywatna kopia gry w MT35, ustawienia jak w
[35](35-multitexturing.md) (`flip=1`, `lazyfinish=0`, `frametimes=1`, `worldprobe=0`).
Kolejność 1, 3, 3, 1. Do AGP trafiły 52 tekstury z jednym poziomem (szczyt 1924 KB), w tym
22 mapy światła.

| `agptex` | Suma 1345 odstępów [s] | fps | p99 [ms] | 5% najwolniejszych [ms] |
| ---: | ---: | ---: | ---: | ---: |
| 1 (pierwszy przebieg) | 52,65 | 25,6 | 81,8 | 71,37 |
| 3 | 52,55 | 25,6 | 79,5 | 70,26 |
| 3 | 52,55 | 25,6 | 79,4 | 70,22 |
| 1 | 52,55 | 25,6 | 79,9 | 70,43 |

Bez różnicy. Na ekranie w grze mapa światła jest powiększona znacznie mocniej niż
w GLBENCH, więc jej pobieranie jest małe (zgodne z `q3m10` i z wariantem 3 w 35).
`agptex=3` zostaje jako opcja diagnostyczna. Wartość domyślna `agptex=1` bez zmian.

## 4. Rejestr 0x2D34 i jednostka 1 z mipmapami

**Objaw.** W `lmsw` (jednostka 0: mapa 128×128, jedno gniazdo; jednostka 1: tekstura
256×256 z mipmapami w gniazdach 1–9; skala 1:1) krawędzie szachownicy mają dwa piksele
przejścia o wagach 25% i 75%. To poziom 1 powiększony dwukrotnie (pewne z obrazu).

**Przyczyna (pewne).** Znaczenie bitów 0–9 rejestru 0x2D34 zależy od filtra mipmap
jednostki 1. Oryginał (funkcja ustawiająca teksturę etapu 1) wpisuje numer gniazda
w bity 5–9 tylko wtedy, gdy etap 1 nie ma filtra mipmap. Z filtrem mipmap zostawia tam
przesunięcie LOD etapu 1, tak jak w 0x2D30 dla jednostki 0, a pierwsze gniazdo daje wtedy
0x2D38 (bity 24–27). ICD zawsze wpisywał `first1 << 5`. Bez mipmap to dobrze wybiera
gniazdo, dlatego mapy światła Quake 3 rysowały się poprawnie. Z mipmapami układ czyta to
jako przesunięcie LOD o +first1 poziomów, czyli o liczbę gniazd jednostki 0. Wcześniejsza
próba z przesunięciem LOD w tych bitach dla wszystkich tekstur zepsuła mapy światła (bez
mipmap pole wybiera gniazdo, a zero dało gniazdo 0: w `lm` i w scenie 8 `GLBENCH z`
tekstura bazowa zamiast mapy).

**Poprawka** (`gl/hwtri.c`, `build_tex_block` i `eval_unit`): z filtrem mipmap bity 0–9
rejestru 0x2D34 = przesunięcie LOD jednostki 1 (razem z `lodfix`, jak dla jednostki 0),
bez mipmap bity 5–9 = numer gniazda. Pole przesunięcia LOD obu jednostek idzie tylko
z filtrem mipmap, jak w oryginale.

**Sprawdzenie na Tecrze** (`GLBENCH m y`: test `m` z poziomami w różnych kolorach na
jednostce 1, na jednostce 0 biała tekstura 1×1, 2×2 i 8×8, czyli 1, 2 i 4 gniazda; ICD
= HEAD z poprawką i bez niej, prywatne DLL w `C:\TRIDTEST\MT38` i `MT38H`):

| | 1 gniazdo | 2 gniazda | 4 gniazda |
| --- | ---: | ---: | ---: |
| bez poprawki: prostokąty różne od GL (z 25) | 21 | 25 | 25 |
| bez poprawki: przesunięcie poziomu | +1 | +2 | +4 (do obcięcia łańcucha) |
| z poprawką: prostokąty różne od GL | 0 | 0 | 0 |

Oba filtry (`NEAREST_MIPMAP_NEAREST` i `LINEAR_MIPMAP_NEAREST`) dają to samo. Z poprawką
`m` (jednostka 0) bez zmian (0 różnic, te same wiersze w perspektywie), 9 obrazów
`GLBENCH z` identycznych ze wzorcem `g4b/vr1`, `lm` i `lmsame` identyczne jak przed
poprawką. `lmsw` i `q3sw` różnią się od `lm` i `q3` tylko zaokrągleniem iloczynu
(3,6% pikseli, o 1 LSB kanału 5-bitowego); przed poprawką `lmsw` różnił się w 34% pikseli.

**Wybór poziomu w perspektywie (prawdopodobne, ograniczenie układu).** Na płaszczyźnie
z testu `m` jednostka 1 bierze dokładniejsze poziomy niż GL i jednostka 0:

| | Wiersze zmiany poziomu (kolumna 320, od dołu) |
| --- | --- |
| jednostka 0 (`m`, jak GL) | 0:1 69:2 119:3 155:4 180:5 197:6 210:7 219:8 |
| jednostka 1 (`m y`, z poprawką) | 0:0 58:1 149:2 194:3 217:4 229:5 234:6 237:7 |

Dla tej płaszczyzny w środkowej kolumnie ∂u/∂x ≈ 0,4·w teksela na piksel,
a ∂v/∂y ≈ 0,2·w². Jednostka 1 zmienia poziom dokładnie tam, gdzie log2(0,4·w) przechodzi
przez x,5 (wiersze 58, 149, 194, 217). Zgadza się to z pochodną v liczoną jako
w·∂(v/w)/∂y, bez członu z gradientem 1/w (dla tej płaszczyzny 0,2·w, więc decyduje u).
Jednostka 0 liczy pełny wzór. Bity 13/29 rejestrów pitch nie mają na to wpływu: wariant
jak w oryginale (zgaszone tylko we wspólnym rejestrze ostatniego gniazda jednostki 0
i pierwszego jednostki 1) i wariant z bitami zapalonymi wszędzie dają te same wiersze
(`C:\TRIDTEST\MT38P1`, `MT38P2`). Na prostokątach bez perspektywy różnicy nie ma.
Skutek: tekstura z mipmapami na jednostce 1 na powierzchniach widzianych pod ostrym kątem
jest ostrzejsza niż w GL (możliwe migotanie). W Quake 3 mapy światła nie mają mipmap;
z mipmapami na jednostce 1 jest tylko niebo (niżej). Obejście kosztowałoby przesunięcie LOD
liczone na trójkąt, czyli zmianę rejestru 0x2D34 przy każdym pochyłym trójkącie; nie robimy
tego.

**Quake 3 z poprawką** (`demo001`, 1024×768, pełny ekran, profil jak w sekcji 3; prywatne
ICD przed poprawką (A) i po niej (B) w `C:\TRIDTEST\MT35`, zbudowane z `TGL_DIR`
= `C:\TRIDTEST\MT35`). Gra składa dwie warstwy chmur nieba (po 8 poziomów) w multiteksturę,
a ICD obcina łańcuch do 8 + 2 gniazd (wpis „łańcuch mipmap obcięty … 8 + 8”). Przed poprawką
jednostka 1 dostawała przesunięcie LOD +8 i zawsze brała ostatnie gniazdo, czyli poziom 1:
druga warstwa chmur była rozmyta. Po poprawce bierze poziom 0 tam, gdzie niebo jest
powiększone, jak GL.

| Pomiar | A (przed) | B (po) |
| --- | --- | --- |
| suma 1345 odstępów, `frametimes=1` [s] | 52,59 / 52,58 | 52,56 / 52,52 |
| fps gry | 25,6 / 25,6 | 25,6 / 25,6 |
| siatka próbek `grid=1`: różnice między przebiegami tego samego ICD | 34 | 51 |
| różnice systematyczne A↔B poza obszarem komunikatów (z 1 378 304 próbek) | 9 613 | 9 614 |

Różnice A↔B są w 729 z 1346 klatek, prawie wszystkie do 16/255 (największa 99), w górnej
części ekranu. Pełne zrzuty klatek 54, 501 i 819 (`fullshot`): różni się tylko niebo
(64–96 tys. pikseli, największa różnica kanału 17–41); w B druga warstwa chmur ma więcej
szczegółów. Reszta obrazu identyczna, czas bez zmian.

**Przy okazji z oryginału** (do sprawdzenia na sprzęcie): oryginał używa 12 gniazd
(0–11; adresy do 0x2D7C, pitch 0x2D94, szerokości do 0x2DAC, wysokości do 0x2DC4) i przy
przepełnieniu dzieli je 6 + 6, a ICD zakłada 10. Bity 13/29 pitch oryginał zapala także
w gniazdach jednostki 1, a gasi tylko we wspólnym rejestrze ostatniego gniazda jednostki 0
i pierwszego jednostki 1 (wcześniejszy opis w [08](08-rejestry-3d.md), „zgaszone
w gnieździe jednostki 1”, wynikał z przypadku jednego gniazda jednostki 1 o numerze
nieparzystym).

## 5. Co zostaje dla multitekstury

| Pomysł | Wynik |
| --- | --- |
| Biała lub stała mapa światła → jedna jednostka | 0,0% pola (sekcja 1, [35](35-multitexturing.md)) |
| Paleta 8-bitowa dla map | 600–2370 kolorów na stronę |
| Prostszy kombiner, najbliższa próbka mapy | bez zmiany czasu ([35](35-multitexturing.md)) |
| Mapy światła w AGP | bez zmiany czasu (sekcja 3) |
| CPU: zmiany map, `eval_tex` | ok. 0,1 ms ([27](27-plan-wydajnosci.md), W4) |
| Dwa słowa UV więcej na wierzchołek | przy wspólnej krawędzi (9–10 słów) poniżej progu 15 słów z `TRICOST`, więc bez kosztu ([33](33-plan-d3d.md)). Najwyżej ok. 0,1 ms dla trójkątów z trzema nowymi wierzchołkami |
| LOD +1 tekstury bazowej | −1,44 ms, zmienia obraz (`lodfix` trzyma regułę OpenGL) |
| Zamiana jednostek (mapa w 0, tekstura w 1) | zmienia obraz w perspektywie (sekcja 4) |

Koszt multitekstury w Quake 3 zmniejszy tylko rysowanie mniejszej liczby pikseli świata.
Po `frontsort` zostaje ok. 227 tys. nadpisań świata na klatkę. Kolejność pojedynczych
trójkątów usuwa z tego ok. 29 tys. ([09](09-wydajnosc-opengl-16bpp.md), „Kolejność
rysowania świata”), czyli ok. 0,35 ms. Pełny prepass Z kosztowałby więcej, niż oszczędza
(szacunek z kosztów `z`, `zodrz` i `q3`).

## Odtworzenie

```sh
python3 -I tools/tecra/q3/lmconst.py work/tecra/q3demo/pak0.pk3 2
make -C tools/tecra/bench build/glbench.exe
make -C gl -j8 B=../work/results/mt38/agp                  # agptex=3 w INI
make -C gl -j8 WORLD=probe B=../work/results/mt38/q3probe  # ICD dla MT35
```

Jednostka 1 z mipmapami (sekcja 4): `GLBENCH m y` z prywatnym ICD z poprawką
(`C:\TRIDTEST\MT38`) i bez niej (`MT38H`), warianty bitów pitch w `MT38P1` i `MT38P2`;
wyniki w `work/results/mt38/u1` (`head-my`, `fix-my`, `fix-m`, `p1-my`, `p2-my`,
`fix-z`, `fix-pkr`, obrazy w `img/` i `work/results/glbz/mt38u1`).

GLBENCH w katalogu `C:\TRIDTEST\MT38` razem z prywatnym `TRIDGL.DLL` (biblioteka
z katalogu programu ma pierwszeństwo przed systemową). INI i log wspólne
(`C:\TRIDTEST\TRIDGL.INI`), `agptex=1` albo `3` dopisane na czas serii. Wyniki lokalne
w `work/results/mt38` (`p1`, `p2` systemowy ICD; `C1`, `D1`, `C3`, `D3` z `agptex`;
`img1`, `img3` obrazy; `q3/` logi gry). Kolumny ns/px: (czas klatki − `pusty`)
/ (8 × 640 × 480). Po seriach przywrócono DLL i INI w MT35, wspólny INI i poprzedni
`C:\TRIDTEST\GLBENCH.EXE`. Nowy GLBENCH został w MT38.
