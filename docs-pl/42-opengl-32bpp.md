# OpenGL w 32 bpp

23.12.2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL `new` · `GLBENCH B`, `PIPETEST`

**Stan.** ICD rysuje układem także przy pulpicie i trybach 32 bpp, w oknie i w pełnym ekranie
z Flipem. Wcześniej takie okna w całości rysował procesor: scena `q3` z `GLBENCH` (640×480) trwała
1,23 s na klatkę, teraz 8,6 ms. 32 bpp jest wolniejsze niż 16 bpp i nie zmieni tego sterownik:
ogranicza je przepustowość pamięci karty, a kolor i Z zajmują dwa razy więcej bajtów. Więcej kosztuje
przy tym bufor Z 24+8 niż sam kolor.

Quake 3 Arena Demo 1.11, `demo001`, pełny ekran, ustawienia domyślne ICD:

| Kolor i Z | 640×480 | 1024×768 |
| --- | ---: | ---: |
| 16 bpp, Z16 | 61,7 | 29,7 |
| 32 bpp, Z24S8 (to dostaje Quake 3 po wybraniu 32 bitów) | 45,7 | 15,5 |
| 32 bpp, Z24S8, `zslice=8` | 47,9 | 16,5 |
| 32 bpp, Z16 (`z16=1` albo ustawienie w grze) | 55,0 | 21,3 |

**Dwie opcje dla szybkości**, obie w sekcji `[gl]` pliku `C:\TRIDTEST\TRIDGL.INI`, obie domyślnie
wyłączone, bo zmniejszają dokładność Z:

- `z16=1`: w 32 bpp tylko formaty z buforem Z 16 bit. Największy zysk. Dokładność Z jak w trybach
  16 bpp, a gra, która używa szablonu (np. cienie `r_shadows 2`), nie dostanie go.
- `zslice=8`: bufor Z czyszczony naprawdę co ósmą klatkę (sekcja 3). Szablon zostaje, z 24 bitów Z
  zostaje 21. Wartości 2, 4, 8 i 16 zabierają 1, 2, 3 i 4 bity.

## 1. Co robi ICD

**Formaty pikseli** (pulpit 32 bpp), w tej kolejności:

| Kolor | Z i szablon | Bufor tylny |
| --- | --- | --- |
| XRGB8888 | 24+8 | tak |
| XRGB8888 | 16 | tak |
| ARGB8888 | 24+8 | tak |
| ARGB8888 | 16 | tak |
| XRGB8888, ARGB8888 | 24+8 | nie |

Formaty bez alfy są pierwsze, bo cel z alfą odbiera część skrótów (`sqclip`: czarny teksel z alfą 1
zmieniałby alfę celu). Z `z16=1` lista ma te same kolory, ale tylko Z16.

**Cel, mieszanie, maski.** Kody celu 0x2C54, osobne pola koloru i alfy w 0x2C3C oraz dziwne maski
0x2C94 przy ARGB8888 opisuje [08](08-rejestry-3d.md). Dzięki osobnym polom układ sam robi
`glBlendFuncSeparate` i alfę celu, a maskę „samo RGB” albo „sama alfa” zastępuje mieszanie z parą
zero, jeden. Programowo zostaje to samo co w 16 bpp.

**Clear.** Z24S8 czyści jedno wypełnienie 32-bitowe silnika 2D słowem `Z << 8 | szablon`, tak jak
Clear Direct3D w oryginale. Pisze ono zawsze całe słowo, więc ICD pamięta wspólną wartość szablonu
całego bufora. Gdy zna ją, czyści samo Z tą samą drogą. Gdy program zmienił szablon rysowaniem,
samo Z albo sam szablon czyści czworokąt 3D. Format piksela w komendzie 2D (0x2124 bity 8–15:
1 = 16 bpp, 2 = 32 bpp) należy do operacji, nie do trybu ekranu, dlatego kopie tekstur przez bufor
pośredni (`texstage`) działają bez zmian.

**Tekstury najpierw w AGP.** W 32 bpp kolor i Z zajmują całą szynę pamięci karty, a tekstury z AGP
przychodzą inną drogą. `agptex=1` umieszcza więc w 32 bpp nowe tekstury od razu w AGP, a w 16 bpp jak
dotąd dopiero po zapełnieniu karty. Teksturę zmienioną po pierwszym użyciu ICD przenosi do karty, bo
tylko tam zmiana idzie kopią w liście, bez czekania na układ.

| Quake 3 640×480, ta sama wcześniejsza wersja ICD | tekstury w karcie | tekstury w AGP |
| --- | ---: | ---: |
| 32 bpp, Z24S8 | 44,1 fps | 46,0 |
| 32 bpp, Z16 | 54,0 | 54,3 |
| 16 bpp, Z16 | 61,6 | 57,8 |

`tex32=0` (domyślnie) zostawia tekstury bez podanego rozmiaru w formatach 16-bitowych także w 32 bpp:
mniej bajtów na teksel, a różnicę widać tylko na łagodnych przejściach. `tex32=1` daje pełne 8 bitów.

`bgdefer`, `alphazero`, `guard`, `texstrip` i Flip z trzema buforami działają w 32 bpp tak samo.
`bgdefer` liczy progi także dla Z24. `sqclip` i `alphaclip` wymagały przy Z24S8 innej drogi (sekcja 5).

## 2. Gdzie idzie czas

`PIPETEST f`: dwie warstwy 1024×768 poza ekranem, jeden kolor bez tekstur, czas w µs. Dwa przebiegi
zgodne w granicach 1%.

| Kolor i Z | bez Z | Z odrzuca | test Z | test i zapis Z | zapis bez testu |
| --- | ---: | ---: | ---: | ---: | ---: |
| 16 bpp, Z16 | 6046 | 3655 | 8781 | 12 784 | 8380 |
| 32 bpp, Z16 | 7252 | 3797 | 12 508 | 16 911 | 12 090 |
| 16 bpp, Z24S8 | 6046 | 7244 | 11 833 | 20 630 | 12 098 |
| 32 bpp, Z24S8 | 7252 | 7239 | 15 464 | 24 945 | 16 553 |

- **Ogranicza pamięć** (pewne). Test i zapis to 6, 8 i 12 bajtów na piksel (16/Z16, 32/Z16, 32/Z24S8),
  czyli za każdym razem ok. 740–760 MB/s. Tak samo wychodzi w `GLBENCH p` z teksturami:

  | µs na warstwę 1024×768 | 16/Z16 | 32/Z16 | 32/Z24S8 |
  | --- | ---: | ---: | ---: |
  | sam kolor | 2045 | 2252 | 2264 |
  | test i zapis Z | 5423 | 7848 | 12 764 |
  | odrzucona przez Z | 1463 | 986 | 3473 |
  | dwie tekstury z Z (świat Quake 3) | 9876 | 8843 | 13 130 |
  | dwie tekstury, Z i dodawanie | 8886 | 11 149 | 13 297 |
  | mieszanie z alfą | 5152 | 8408 | 10 597 |

- **Odświeżanie ekranu** 1024×768 w 32 bpp przy 60 Hz to 189 MB/s z ok. 870 MB/s, dwa razy więcej niż
  w 16 bpp (obliczone). Dlatego klatka Quake 3 w 1024×768 trwa 2,95 raza dłużej niż w 640×480
  przy 2,56 raza większej liczbie pikseli.
- Format Z „24 bit” (0x2C28 bity 16–17 = 1) zapisuje naprawdę 16 bitów i nie jest szybszy (pewne).

**Procesor.** Obie głębie kolorów korzystają z tego samego kodu trójkąta i zmiany stanu, więc pierwsza
wersja obsługi 32 bpp spowolniła też 16 bpp o ok. 1%. Przyczyny (pewne, `cpuprof=1` i kod maszynowy):

- Po kilkunastu warunkach z `return` GCC uznawał resztę `hw_tri` za zimny kod, optymalizował ją pod
  rozmiar i kopiował każdy wierzchołek przez `rep movsl`, wolne na Pentium III. Rzadkie gałęzie są teraz
  oznaczone (`RARE` w `gl/hwtri.c`), a dodatki dla Z24S8 i `coverage` mają osobne funkcje.
- Zmiana stanu czytała kilka nowych linii pamięci, po ok. 80 taktów każda. Teraz robi to tylko tryb,
  który ich potrzebuje, a tekstura niezmieniona od ostatniego użycia nie sprawdza za każdym razem
  wszystkich poziomów mipmap (`hwtex_validate`).

Quake 3 640×480 w 16 bpp: 61,7 wobec 61,4 fps przed obsługą 32 bpp (średnie z pięciu par przebiegów na
przemian). Różnica mieści się w rozrzucie pojedynczych przebiegów (±0,7), więc 16 bpp nic nie straciło.

## 3. Plastry Z (`zslice`)

Pełny Clear Z24S8 kosztuje układ tyle co cała warstwa koloru: ok. 3,6 ms w 1024×768. Da się go
zwykle pominąć. Zakres Z okna 0…1 zajmuje wtedy nie cały bufor, tylko jeden z N równych plastrów,
a kolejna klatka dostaje następny plaster, bliższy widza. Wszystko, co zostało z poprzednich klatek,
leży dalej niż bieżący plaster, więc dla testu Z wygląda jak wyczyszczone do 1. Dopiero po N klatkach
trzeba wyczyścić naprawdę.

- **Kiedy działa.** Clear całego bufora do 1, format Z24S8, szablon nieruszany albo czyszczony do
  wartości, którą cały bufor już ma. W innym przypadku ICD czyści normalnie i zaczyna od pierwszego
  plastra. `zslice` nie działa razem z `zskip` i `coverage` (liczą Z w całym zakresie).
- **Z równe dokładnie 1.** „Dalej niż plaster” i „równe 1” to nie to samo dla testów LESS, EQUAL,
  GEQUAL i NOTEQUAL. Gdy program rysuje na Z = 1 z takim testem, ICD najpierw raz na klatkę wpisuje
  dokładne 1 tam, gdzie nic nie narysowano. Kto robi to stale, dostaje po 16 takich klatkach zwykłe
  czyszczenie. Niebo gier idzie z LEQUAL i tego nie wywołuje.
- **Rysowanie programowe i odczyt Z** przeliczają wartości w `gl/surf.c`, więc program widzi zwykłe
  0…1. Jednostka `glPolygonOffset` to najmniejsza różnica w plastrze.
- **Zapas.** Najbliższa 1/64 plastra jest pusta, żeby zaokrąglenie układu nie weszło w zakres
  następnej klatki.
- **Zysk.** Quake 3 1024×768: 86,9 → 81,8 s, czyli −3,8 ms na klatkę. 640×480: 29,4 → 28,1 s
  (−1,0 ms). W lekkich klatkach 640×480 układ czekał potem na procesor, więc nie widać całej oszczędności.
- **Obraz.** W 12 klatkach Quake 3 `zslice=8` różni się od `zslice=0` o 1–121 pikseli z 307 tys., czyli mniej więcej
  tyle, ile dwa identyczne przebiegi (0–110, sekcja 4).

## 4. Dokładność Z w układzie

- **Zamiana Z wierzchołka** (`PIPETEST z`, pewne): układ zapisuje część całkowitą z·2²⁴, a 1,0
  jako 0xFFFFFF. W Z16 to górne 16 bitów tej samej liczby. ICD tak samo liczy teraz wartość Clear,
  więc Clear do Z pośredniego zgadza się z rysowaniem na tym samym Z.
- **Interpolacja w Z24S8** (`GLBENCH d` z formatem 24 bit, ok. 5200 trójkątów zdegenerowanych, cienkich
  i stromych, 17,5 tys. pikseli, pewne): najwyżej jedna jednostka 2⁻²⁴ ponad największe Z wierzchołków
  i ani razu poniżej najmniejszego.
- **Dwie tekstury i test Z:** znana usterka układu ([41](41-plan-pasy-tekstur.md), etap 0: pojedyncze
  piksele z Z sąsiada, za każdym razem inne) występuje też w 32 bpp. Przez nią dwa identyczne przebiegi
  `demo001` różnią się w klatce 640×480 o 0–110 pikseli z 307 tys. Przy Z24S8 widać ją ok. cztery razy
  częściej niż przy Z16: w scenach `GLBENCH n` złych jest 132–223 pikseli zamiast 26–63 (pewne), bo Z sąsiada
  częściej różni się w 24 bitach niż w 16 (prawdopodobne).

## 5. Światła i duże sprite'y przy Z 24 bit (`sqclip`, `alphaclip`)

Oba przyspieszenia ograniczają rysowanie do części trójkąta, w której tekstura coś zmienia. W 16 bpp
`sqclip` tnie trójkąt na procesorze, a `alphaclip` zawęża nożyczki. Przy Z24S8 obie drogi gubiły
piksele: światła Quake 3 (drugie przejście z testem EQUAL) miały raster dziur. To samo dotyczyło
sprite'ów leżących dokładnie na ścianie i formatu Z24S8 w 16 bpp.

**Przyczyna** (pewne, `GLBENCH E` i `G`, 800 losowych trójkątów, 640×480 i 1024×768):

| Zmiana przy tym samym trójkącie | Wpływ na Z |
| --- | --- |
| kolejność wierzchołków | żaden |
| lewa, prawa i dolna krawędź nożyczek | żaden |
| górna krawędź nożyczek (0x2C80 bity 16–26) | do 3 kroków 2⁻²⁴ plus nachylenie: do 1/1900 z \|dz/dx\| w 640×480, 1/1350 w 1024×768 |
| nowe wierzchołki z obcinania | krok lub więcej, w zależności od zaokrągleń |

Górna krawędź zmienia wiersz, od którego układ zaczyna liczyć. Błąd rośnie z liczbą pominiętych
wierszy, jakby nachylenie krawędzi miało ok. 20 bitów ułamka (prawdopodobne). Z16 odcina te kroki,
więc w 16 bpp widać najwyżej pojedyncze piksele.

**Rozwiązanie.** Układ dostaje cały, niezmieniony trójkąt, a nożyczki zostawiają z niego poziome pasy
wokół oświetlonej części (`gl/sqband.h`, najwyżej 16 pasów, liczba według kosztu). Gdy pas ma
zawężoną górę, trójkąt idzie z testem LEQUAL i Z bliższym o 4 kroki plus |dz/dx|/512, czyli o więcej,
niż wynosi błąd. Zwykle to mniej niż 1/10 najmniejszego kroku Z16.

Test EQUAL wolno tak zamienić tylko wtedy, gdy ten sam trójkąt zapisał już Z z testem LESS albo
LEQUAL, bo wtedy w buforze nie ma nic dalszego. ICD pamięta więc skróty wierzchołków dużych trójkątów
od ostatniego Clear Z. Bez takiego dowodu góra zostaje otwarta i trójkąt idzie w jednym prostokącie.
Trójkąty zapisujące Z nigdy nie są zawężane. Pasy pionowe `texstrip` zmieniają tylko lewą i prawą krawędź,
więc są bezpieczne w obu formatach Z. `alphaclip=1` i `alphaclip=3` działają przy Z24S8 jak `alphaclip=2`.

Program, który sam zmienia górną krawędź `glScissor` między przejściami z testem EQUAL, trafi na ten sam
błąd układu. Sterownik tego nie poprawia.

| Quake 3 `demo001`, 32 bpp, Z24S8 | 640×480 | 1024×768 |
| --- | ---: | ---: |
| `sqclip=0` | 30,6 s | 90,8 s |
| jeden prostokąt z otwartą górą | 29,8 | 88,4 |
| pasy z zawężoną górą tam, gdzie jest dowód (obecnie) | 29,4 | 86,9 |
| pasy zawężone zawsze, bez poprawki Z (granica zysku, obraz z dziurami) | 29,4 | 86,5 |

**Co zostaje.** Zawężona góra przesuwa też o ułamek piksela początek krawędzi. Piksel, przez którego środek
przechodzi dokładnie krawędź trójkąta, może nie dostać światła albo dostać je dwa razy. W scenach
`GLBENCH l` jest takich 12–21 na 307 tys. (przed poprawką brakowało światła w ok. 2000). W 12 klatkach
Quake 3 różnica wobec `sqclip=0` to 0–135 pikseli, a między dwoma identycznymi przebiegami 0–110.

W Z16 zostało obcinanie geometrii, bo jest szybsze. Na bardzo stromych powierzchniach (35 tys. kroków 2⁻²⁴
na piksel w `GLBENCH B`) gubi ono 1–3% oświetlonych pikseli, na zwykłych do 0,2%. Tak było
także przed obsługą 32 bpp.

## 6. Sprawdzone bez zysku

| Pomysł | Wynik |
| --- | --- |
| Zapis bez testu Z (ALWAYS) tam, gdzie wiadomo, że piksel jest najbliżej | Tańszy o 1/3, ale dowód na kafelkach obejmuje tylko 0,05 ekranu na klatkę z 1,27 możliwego (model na śladzie `demo001`, 43 klatki) |
| Odstęp między kolorem a Z (banki SDRAM), `PIPETEST g`, 50 odstępów | czas zmienia się o najwyżej 1,5% |
| Bit 29 rejestru 0x2C84 przy 32 bpp | bez wpływu na czas i obraz |
| `zskip=2`, `zskip=4`, `texstrip=2` z Z24S8 | 640×480 45,9–46,0 fps, 1024×768 15,6 fps, czyli bez zmiany |
| `frontsort=1` | sortuje tylko przy Z16, więc z Z24S8 nic nie robi |
| Bufor Z „24 bit” | patrz sekcja 2 |

## 7. Naprawiony błąd: swrast z Z16 pisał po pamięci DOS-u

Nowy test wykrył błąd starszy niż obsługa 32 bpp, obecny także w 16 bpp. Linie z wzorkiem
(`GL_LINE_STIPPLE`) i wygładzone (`GL_LINE_SMOOTH`) rysuje swrast. Przy teście Z i buforze Z16 Mesa brała adres
bufora z `rb->Data`, w naszych buforach pustego, więc czytała i zapisywała pamięć od adresu 0, czyli w Windows 98
pamięć DOS-u i 16-bitowych modułów. Skutek: linie bez poprawnego testu Z i ryzyko zawieszenia
systemu. Na Tecrze test nadpisał 61 bajtów kodu `TRID_KEY.DLL` w pamięci (plik na dysku był cały);
zostały przywrócone bez restartu i sprawdzone z plikiem.

Poprawka: bufory Z nie podają już Mesie wskaźnika (`gl/surf.c`, `get_pointer`), a łatka
`gl/mesa-patches/0006` pozwala na dwie szybkie funkcje trójkątów tylko dla buforów samej Mesy. Po
poprawce ten sam test nie zmienia pamięci DOS-u i przechodzi.

## 8. Sprawdzenie

| Co | Wynik |
| --- | --- |
| `GLBENCH B` z Z24S8: 32 bpp z alfą i bez, 640×480 i 1024×768, `zslice` 0, 2, 8 i 16, oraz 16 bpp | 0 błędów. Sprawdza liczbowo Clear, wszystkie pary mieszania, maski, szablon, linie i drugą warstwę na własnej powierzchni (36 scen `overlay`) |
| `GLBENCH B` z Z16, 32 i 16 bpp | 0 błędów poza światłem na stromych powierzchniach (sekcja 5) |
| ten sam test na wcześniejszych wersjach ICD | wykrywa obie wersje naprawionego błędu: `sqclip` z zawężoną górą bez poprawki Z 11 błędów, ze stałą poprawką 6 |
| sceny `GLBENCH` w 32 bpp wobec tych samych w 16 bpp, 37 obrazów | różnice kolorów z zaokrąglenia do RGB565, do 25/255. Bardziej różnią się tylko piksele na krawędziach świateł (10–17 na klatkę, sekcja 5) i szum układu (sekcja 4) |
| okno 640×480 na pulpicie 32 bpp, 9 obrazów | wobec 16 bpp do 10/255 |
| **16 bpp, ICD sprzed zmian i nowy**, 46 obrazów `GLBENCH` | 42 identyczne, w 4 po 8–32 pikseli, tyle samo między dwoma przebiegami nowego ICD |
| Quake 3 `demo001`, 12 pełnych klatek 32 bpp | `sqclip` i `zslice=8` w granicach szumu układu |
| inne programy w 32 bpp, 640×480, pełny ekran | GLExcess, 12 scen z Z16: 1605 XSMarks (16 bpp: 1744 na wersji ICD z 21.12). Quake 2 Demo, Z24S8: 40,6 fps. Serious Sam Demo, Z24S8, 100 s intra i dem: 33,8 fps (16 bpp: 48,3). Wszystko rysuje układ, w logu nie ma błędów |
| bufory poza ekranem (`GLBENCH w`), XRGB8888 i ARGB8888 | 0 błędów |

## 9. Odtworzenie

```sh
make -C gl && make -C tools/tecra/bench
python3 -I tools/tecra/tecractl.py put gl/build/tridgl.dll 'C:\WINDOWS\SYSTEM\TRIDGL.DLL'
tools/tecra/q3/glini.sh "log=1;zslice=8"
python3 -I tools/tecra/tecractl.py run --timeout 60 'C:\TRIDTEST\GLBENCH.EXE' 'C:\TRIDTEST\GLBENCH.TXT' hAsDB
python3 -I tools/tecra/tecractl.py run --timeout 60 'C:\TRIDTEST\PIPETEST.EXE' 'C:\TRIDTEST\PIPE.TXT' f
tools/tecra/q3/q3run.sh q32 r_fullscreen 1 r_mode 6 r_colorbits 32 r_depthbits 24 r_stencilbits 8
```

- Litery `GLBENCH`: `h` pełny ekran w 32 bpp, `H` 1024×768, `A` alfa, `s` szablon, `D` Z 24 bit, `B` test
  poprawności (z podtestem `overlay`: światła i sprite'y na własnej powierzchni), `E` i `G` co zmienia Z
  tego samego trójkąta.
- Pasy z `gl/sqband.h` sprawdza na Macu `tools/tecra/tests/sqband.c` (ok. 15 tys. losowych trójkątów, piksel
  po pikselu). Polecenie jest w nagłówku pliku.
- Quake 3 zapisuje `r_colorbits`, `r_depthbits` i `r_stencilbits` w `q3config.cfg`, więc w pomiarach
  podawać wszystkie trzy.
- Zrzuty ekranu przez GDI (`GLBENCH z`) robić z `flip=0;lazyfinish=0`. Przy Flipie GDI widzi inny
  bufor, a przy `lazyfinish=1` może odczytać ekran, zanim wątek ICD uruchomi ostatnią kopię.
- Wyniki lokalne: `work/results/gl32/`, `work/results/q3/`.
