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
`bgdefer`, [09](09-wydajnosc-opengl-16bpp.md)). Przy okazji wyszła nieprawidłowość:
tekstura z mipmapami w jednostce 1 bywa próbkowana o poziom za nisko (sekcja 4).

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

`lmsw` i `q3sw` (zamienione jednostki) nie mierzą tego, co miały: jednostka 1 próbkuje
tam niższy poziom mipmapy (sekcja 4). Zamiana jednostek pozostaje nierozstrzygnięta, ale
po sekcji 3 nie ma już powodu jej badać.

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

**Próba.** W `lmsw` (jednostka 0: mapa 128×128, jedno gniazdo; jednostka 1: tekstura
256×256 z mipmapami w gniazdach 1–9; skala 1:1) krawędzie szachownicy mają dwa piksele
przejścia o wagach 25% i 75%. To poziom 1 powiększony dwukrotnie (pewne z obrazu).
W `lmsame` tego nie ma, ale tam łańcuch jednostki 1 jest obcięty do jednego gniazda.
Hipoteza, że bity 0–9 rejestru 0x2D34 to przesunięcie LOD jednostki 1 (jak w 0x2D30),
a nie numer gniazda, okazała się fałszywa. ICD z przesunięciem LOD w tych bitach rysował
w jednostce 1 gniazdo 0: w `lm` i w scenie 8 `GLBENCH z` teksturę bazową zamiast mapy
(307 200 różnych pikseli wobec wzorca). **Bity 5–8 rejestru 0x2D34 wybierają pierwsze
gniazdo jednostki 1** (pewne, tak jak w [08](08-rejestry-3d.md)). Zmianę wycofano,
systemowy ICD na Tecrze nie był zmieniany.

**Otwarte.** Dlaczego jednostka 1 z mipmapami bierze poziom niżej. Sprawdzić testem
z różnymi kolorami poziomów (jak `GLBENCH m`) na jednostce 1 przy jednostce 0 z 1, 2 i 3
gniazdami. W Quake 3 to rzadkie, bo mapy światła nie mają mipmap (wpis „łańcuch mipmap
obcięty … 8 + 8” raz na klatkę). Dotyczy innych programów z teksturami z mipmapami
w drugiej jednostce (tekstury detali).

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

GLBENCH w katalogu `C:\TRIDTEST\MT38` razem z prywatnym `TRIDGL.DLL` (biblioteka
z katalogu programu ma pierwszeństwo przed systemową). INI i log wspólne
(`C:\TRIDTEST\TRIDGL.INI`), `agptex=1` albo `3` dopisane na czas serii. Wyniki lokalne
w `work/results/mt38` (`p1`, `p2` systemowy ICD; `C1`, `D1`, `C3`, `D3` z `agptex`;
`img1`, `img3` obrazy; `q3/` logi gry). Kolumny ns/px: (czas klatki − `pusty`)
/ (8 × 640 × 480). Po seriach przywrócono DLL i INI w MT35, wspólny INI i poprzedni
`C:\TRIDTEST\GLBENCH.EXE`. Nowy GLBENCH został w MT38.
