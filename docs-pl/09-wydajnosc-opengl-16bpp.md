# OpenGL w 16 bpp na Tecrze 8200 — analiza i plan G5

13 grudnia 2026. Punkt odniesienia to Quake 3 Arena Demo 1.11, timedemo
`demo001`, okno 640×480, RGB565, Z16, picmip 1, GL_LINEAR_MIPMAP_NEAREST,
multitekstura i dynamiczne światła. [Metoda i historia pomiarów](07-opengl.md).
Kod przed dalszymi próbami obejmuje rosnące listy AGP i warunkowe `alphazero`.

## Budżet klatki

Przy `dither=0` i `alphazero=1` zmierzyliśmy 43,9 fps (22,8 ms). Pierwszy
cel roboczy to 50 fps i mniej skoków powyżej 33 ms przy zachowaniu obrazu.
Osiągalność 60 fps pozostaje otwarta.

| Cel w fps | Budżet w ms | Do odzyskania w ms |
| ---: | ---: | ---: |
| 45 | 22,2 | 0,6 |
| 50 | 20,0 | 2,8 |
| 55 | 18,2 | 4,6 |
| 60 | 16,7 | 6,1 |

## Co pokazują te same fragmenty dema

Seria diagnostyczna z ditheringiem, przed optymalizacją alfa. Pliki w
`work/results/g5/diag/`. Z każdego przebiegu bierzemy ostatnie 1345 odstępów
między SwapBuffers. W kolumnie „wolne” porównujemy te same 30 indeksów, dla
których w 0.log czas wynosił co najmniej 40 ms. Ostatnia kolumna obejmuje sześć
kolejnych odstępów 937–942, licząc od zera. Czasy są średnimi w ms.

| Plik | Pominięta geometria | fps | Wolne | 937–942 |
| --- | --- | ---: | ---: | ---: |
| 0 | brak | 43,3 | 44,83 | 50,31 |
| 0b | brak, powtórzenie | 43,2 | 44,50 | 50,15 |
| 1 | ONE, ONE | 44,5 | 42,40 | 49,19 |
| 2 | cel ONE, źródło inne niż ONE | 45,9 | 40,91 | 49,80 |
| 4 | mieszanie z celem innym niż ONE | 52,0 | 23,66 | 19,31 |
| 7 | całe mieszanie | 56,8 | 18,98 | 18,35 |
| 8 | dwie tekstury bez mieszania | 51,9 | 40,64 | 50,18 |
| 16 | najwyżej jedna tekstura bez mieszania | 45,1 | 44,59 | 50,65 |

Grupy 4 i 8 skracają demo o zbliżony czas (5,20 i 5,17 s), ale w najwolniejszym
fragmencie dominuje grupa 4. Łącznie 30 wolnych odstępów odpowiada tylko za
0,64 s z 5,20 s różnicy grupy 4. Dla średniej warto uwzględnić też typowe klatki.
Pomijanie geometrii zmienia obraz, w tym HUD, oraz zawartość Z i koszt kolejnych
przejść. Wyników nie sumujemy. Nie ustalono, które konkretne efekty widać
w tym fragmencie. W docelowym ICD nie ma przełącznika skip.

## Przegląd kodu i priorytety

1. **Profil tekstur i mieszania.** W `gl/hwtri.c` po odrzuceniu tylnych ścian
   mamy pozycje ekranowe i stan jednostek. Pole z wyznacznika podzielonego przez
   dwa pozwala znaleźć kosztowne warstwy. To przybliżenie pokrycia przed testami
   Z i alfa. Sprawdzić osobno sceny wolne i typowe, liczbę trójkątów, identyfikatory
   tekstur, współczynniki mieszania i sumę pól. Pomiar nie powinien usuwać HUD.
2. **Przezroczystość.** Sprawdzić, ile pracy można odrzucić przed rasteryzacją.
   W `gl/hwtex.c` przy ładowaniu można wyznaczyć obszar niezerowej alfy.
   Uwzględnić aktualizacje poziomów, mipmapy, filtrację, powtarzanie, kombinery,
   interpolację perspektywiczną, dithering i zapisy Z. Najpierw zbadać całe
   trójkąty. Przycinanie geometrii wymaga dodatkowo kontroli szwów i LOD.
   Wcześniejszy test alfa na układzie działa tylko bez ditheringu sprzętowego.
3. **Przepustowość VRAM.** W GLBENCH p osiem warstw z Clear i SwapBuffers
   kosztuje 13,11 ms dla samego koloru, 23,59 ms z zapisem Z, 19,88 ms dla
   jednej tekstury bez Z, 30,39 ms dla dwóch bez Z i 39,21 ms dla dwóch z Z.
   Odrzucenie wszystkich warstw w addz kosztuje 9,60 ms. W `gl/surf.c` i
   `gl/hwtex.c` DirectDraw przydziela powierzchnie, każdy poziom osobno.
   Zmierzyć wpływ pitch, odstępów i wyrównania buforów przy tej samej liczbie
   pikseli. Konflikty banków SDRAM pozostają hipotezą.
4. **Równoległość CPU i GPU.** Zmierzyć razem z punktem 1. W profilu g1
   `kickwait` to 3,196 ms, w tym `xferwait` 3,132 ms. Czekanie w `hwtri_finish`
   po ostatnim flush pozostaje poza tym pomiarem. Odróżnić przerwy w pracy GPU
   od czasu, gdy GPU pracuje, a CPU czeka. Zachować semantykę glFinish i protokół
   właściciela z HAL. Średnie profilu procesu obejmują ładowanie gry.
5. **Tablice indeksów.** Mesa VBO i TNL przygotowują wierzchołki. `hw_start`
   instaluje atrybuty, a `hw_tri` rezerwuje miejsce i kopiuje dane dla każdego
   trójkąta. Zmierzyć grupowanie indeksów, emisję do AGP i ewentualnie SSE
   Pentium III z zachowaniem ścieżki ogólnej dla obcinania i nietypowych stanów.
   Historyczny tryb null dał 77,7 fps bez rasteryzacji. Test 320×240 pomaga
   wydzielić koszt CPU, ale wynik docelowy mierzymy w 640×480.
6. **Stan.** `drv_update_state` nie przekazuje maski new_state do `hwtri_update`.
   `eval_tex` powtarza walidację, a `build_tex_block` buduje rejestry od nowa.
   Łączne update zajmuje ok. 1,1 ms przy 118 wywołaniach na klatkę. Rozważyć
   selektywną aktualizację po sprawdzeniu utraty powierzchni i zmiany kontekstu.

## Co odłożyć

- Zmiana taktowania pamięci lub układu: poza projektem (decyzja z 13.12.2026,
  zasada w CLAUDE.md, sekcja Bezpieczeństwo).
- Przełączanie buforów zyskało 0,3 fps i zostawiało zmieniony stan CR51.
  Odroczenie SwapBuffers z wątkiem pogarszało wynik.
- Ominięcie ponad miliona powtórzonych zapisów rejestrów tekstur nie przyspieszyło gry.
- Wcześniejszy filtr najbliższy dawał ok. 1%, sam dithering nie zmienił FPS.
- W g1 wejście do silnika zajmuje 10 µs na klatkę, ładowanie tekstur 45 µs,
  szczyt tekstur to 6580 KB bez usuwania z VRAM. Zwiększanie puli ma niski priorytet.
- VertexBufEnable oryginału powodował spowolnienia i zawieszenia.

## Weryfikacja

Każdą zmianę mierzyć wobec kontroli z tym samym ustawieniem ditheringu.
Porównać FPS, p99, liczbę odstępów ≥40 ms, te same indeksy wolnych klatek
i zrzuty obrazu. Rozdzielać wyniki narzędzi diagnostycznych od zwykłego ICD.
Przykład dla pomiaru alfa z [poprzedniej serii](07-opengl.md):

```sh
python3 -I tools/tecra/frametimes.py --last 1345 work/results/g5/diag/g0.log work/results/g5/diag/g1.log
```

## Realizacja — profil pokrycia i synchronizacji

W sekcji `[gl]` ustawić `log=1` i `coverage=1` (domyślnie 0). Włącza to
również `frametimes`. Profil obejmuje jeden strumień rysowania w procesie.
Po zakończeniu dema pobrać TRIDGL.LOG. Lokalne pliki tego etapu są
w `work/results/g5/cover/`. Przykład:

```sh
python3 -I tools/tecra/glcoverage.py work/results/g5/cover/cover1.log --last 1345 --range 937 942
```

Wiersz `cover` zawiera kolejno indeks, czas kickwait i końcowego oczekiwania
glFinish w µs, liczbę takich oczekiwań, liczbę trójkątów poza tabelą i cztery
sumy pola w pikselach (bez mieszania 0–1 i 2 tekstury, z mieszaniem cel ONE
i inne). Dalej dwa rekordy o największym polu wśród trójkątów z mieszaniem.
Pola rekordu to nazwa obiektu GL jednostki 0, para współczynników src/dst
w zapisie szesnastkowym, szerokość i wysokość poziomu bazowego, rejestr 2C04
w zapisie szesnastkowym, liczba trójkątów, pole i część pola z zerową alfą
we wszystkich trzech kolorach wierzchołków. To ostatnie nie uwzględnia alfy
z tekstury. Numer obiektu zależy od kolejności ładowania. Przy dwóch teksturach
rekord grupuje różne obiekty drugiej jednostki. Poza pierwszą dwójką pole
wchodzi tylko do sum grup. Limit to 512 kombinacji stanu na odstęp i 2048
odstępów. Analizator odrzuca niekompletny zapis.

### Wyniki na Tecrze, 640×480, dither=0

Kontrola bez zbierania pól dała 44,0 fps (`cover0`), profil 43,8 fps
(`cover1`). Nie było przepełnienia tabeli. Dane poniżej obejmują wyłącznie
ostatnie 1345 odstępów. Każdy miał dokładnie jedno końcowe oczekiwanie glFinish.

| Próbka | Średni odstęp ms | kickwait ms | koniec glFinish ms | pole z mieszaniem i celem innym niż ONE, tys. px |
| --- | ---: | ---: | ---: | ---: |
| całe demo | 22,84 | 3,26 | 3,49 | 343 |
| 18 odstępów ≥40 ms | 45,02 | 15,80 | 10,33 | 2742 |
| 937–942 | 47,00 | 14,51 | 14,87 | 3566 |

Czasy kickwait i końcowego oczekiwania są rozłączne. Wcześniejszy flush
wewnątrz glFinish może wchodzić do kickwait. CPU czeka na rzeczywistą pracę
GPU. Suma obu czasów nie jest prognozą zysku po zmianie synchronizacji.

**Dominująca tekstura w wolnym fragmencie.** Obiekt 1233, 64×64, SRC_ALPHA
i ONE_MINUS_SRC_ALPHA zajmuje 19,07 mln px w sześciu odstępach, średnio
10,35 powierzchni ekranu na odstęp. W 15 z 18 wolnych odstępów znalazł się
w pierwszej dwójce. W obrębie całego dema wśród dwóch największych warstw
pojawiają się też 1229 (64×64, te same współczynniki) i 1028 (16×16, DST_COLOR
i ONE). W żadnej z tych trzech grup nie zaobserwowano istotnego pola z zerową
alfą wszystkich wierzchołków. Nazwy plików gry i rodzaj efektu nieustalone.

Dodatkowa wersja pomiarowa (`padmask.log`) potwierdziła format ARGB4444.
W poziomie 0 obiektu 1233 aż 2215 z 4096 tekseli ma zerową alfę, ale prostokąt
obejmujący niezerową alfę ma 60×60 (x 3–62, y 1–60). Już bez marginesu filtra
odciąłby najwyżej 12,1% pola pełnego prostokąta UV. Dla 1229 to 2374 z 4096
i obszar 54×50. W obu przypadkach poziomy 2×2 i 1×1 nie zawierają zerowej
alfy. Próbki dużych trójkątów 1233 mają stałe RHW, alfę wierzchołków 140
i często obejmują cały kwadrat UV parą trójkątów. Wniosek: odrzucanie całych
trójkątów na podstawie zerowej alfy wierzchołków ma tu mały potencjał.
Przycięcie do granic poziomu 0 byłoby ryzykowne dla mipmap i filtrowania.
Nie dodano specjalnych przypadków dla numerów tekstur gry.

W całym demie suma pól wynosiła średnio 3,79 powierzchni ekranu, a w odstępach
937–942 aż 14,35. Po odjęciu obu oczekiwań od średniego czasu odstępu zostaje
odpowiednio 16,09 i 17,62 ms. Pozostały czas zawiera grę, Mesę, kod sterownika
i ewentualne inne oczekiwania. Skoki są więc silnie związane z pracą nad
pikselami. Zachowujemy synchronizację glFinish.

### Odstęp wierszy VRAM

Tymczasowy ICD prosił DirectDraw o 32 dodatkowe piksele szerokości przy
przydziale wybranych powierzchni. Wymiary logiczne, obszar rysowania i kopii
pozostały 640×480. W logach sprawdzono rzeczywisty pitch. Próba dotyczy
tylko jednego kroku i nie rozstrzyga kwestii wszystkich wyrównań pamięci.

| Plik | Pitch koloru w B | Pitch Z w B | fps |
| --- | ---: | ---: | ---: |
| cover0 | 1280 | 1280 | 44,0 |
| padz | 1280 | 1344 | 43,8 |
| padc | 1344 | 1280 | 43,7 |
| padboth | 1344 | 1344 | 43,6 |

Brak zysku. Kod do poszerzania buforów wycofany. Warianty z większą
powierzchnią koloru zmieniły też położenie początku Z w pamięci karty.

### Ścieżka wierzchołków i stan Mesy

W `gl/hwtri.c` długość wierzchołka to dokładnie 5, 7 lub 9 słów. Kompilator
MinGW dla zmiennej długości generował w hw_tri cztery miejsca z `rep movsb`
(trzy kopie pełnego trójkąta i osobna kopia przy ponownym użyciu krawędzi).
W `put_vertex` kopiujemy stały nagłówek i po dwie współrzędne na aktywną
jednostkę. W kodzie wynikowym tej funkcji rysującej nie ma już `rep movsb`.
Oznaczanie tekstur jako będących w użyciu przeniesione z każdej rezerwacji
do emisji stanu. Po zmianie stanu, zmianie kontekstu lub rozpoczęciu kolejnej
listy oznaczenie jest odnawiane. Układ listy AGP, culling, obcinanie, kolory
płaskie, przesunięcie Z i ponowne użycie wierzchołków pozostają bez zmian.

Osobny wariant `state` pomijał dodatkowo aktualizację stanu ICD, gdy zmieniły
się tylko tablice lub bieżące atrybuty, a kontekst nadal posiadał listę.
W 640×480 obniżyło to liczbę wywołań update ze 118 do 115 przy wzroście
mierzonego czasu z 1084 do 1124 µs na klatkę. Przy 320×240 kontrola dała
1023 µs, a wariant state 1030 µs. Brak wskazania na zysk. Wycofano zmianę
w swctx.c. Nie testowano jeszcze osobnego przebiegu TNL z SSE ani pamięci
podręcznej pełnych bloków stanu tekstur.

| Wersja | 320×240 fps | 640×480 fps | p99 w 640×480, ms | ≥40 ms w 640×480 |
| --- | ---: | ---: | ---: | ---: |
| Kontrola (base0, cover0) | 59,9 | 44,0 | 42,2 | 18 |
| Stałe kopie i oznaczenie przy emisji stanu (cpu3) | — | 44,1 | 41,7 | 17 |
| Dodatkowo próba selektywnego update (state0, state3) | 62,4 | 44,0 | 41,9 | 17 |
| Końcowy ICD (fast0, fast3) | 61,7 | 44,1 | 41,9 | 17 |

Końcowy ICD i cpu3 mają identyczną sekcję kodu. W 320×240 zysk względem
kontroli wyniósł ok. 3%, w 640×480 różnica 0,1 fps mieści się w rozrzucie.
Nie osiągnięto 50 fps. Dziewięć obrazów GLBENCH z (`dither=1`) w obu
wariantach state i fast pokryło się co do piksela ze wzorcem
`work/results/g5/lazyfin/`. Bez przekroczeń limitu oczekiwania na listy
w końcowych przebiegach. Porównanie obrazów nie obejmowało klatek gry.
Po próbach na Tecrze przywrócono zastane TRIDGL.DLL i TRIDGL.INI.

## G5 — pomiar narożników i wcześniejszy Clear

### Narożniki tekstur

Profil `[gl]`, `log=1`, `coverage=2`, `dither=0`, `alphazero=1`. Zawiera
wszystkie dane z `coverage=1`. Podczas ładowania kwadratowej tekstury RGBA
w formacie ARGB4444 profil skanuje poziom bazowy w RAM. Dla każdego narożnika
wyznacza najmniejszą sumę odległości do dwóch sąsiednich krawędzi wśród
tekseli o niezerowej alfie. Odejmuje dwa teksele zapasu i ogranicza odcięcie
do połowy boku. Odrzuca przypadki REPEAT z niezerową alfą na brzegu tekstury.

W ramach testu `alphazero` liczymy tylko trójkąty o polu co najmniej 4096 px
z jedną jednostką tekstur, alfą pochodzącą z tekstury lub modulowaną, zerowym
biasem, bez przesunięcia Z, z równym dodatnim RHW i UV w zakresie 0–1.
Dla obu składowych UV suma bezwzględnych pochodnych ekranowych ma wynosić
najwyżej pół teksela na piksel. Przy tych założeniach można oszacować pole
odcinane przez każdą przekątną z podobieństwa trójkątów. Wybór poziomu
mipmapy przez GPU pozostaje założeniem. Sterownik nie zmienia geometrii.

```sh
python3 -I tools/tecra/glcoverage.py work/results/g5/corners/area2.log --last 1345 --range 937 942
cc -std=c99 -O2 -Wall -Wextra -Werror tools/tecra/tests/corners.c -o /tmp/corners
/tmp/corners
```

Wiersz `corners` w logu zawiera indeks odstępu, liczbę kandydatów, liczbę
trójkątów z dodatnim odcięciem, pole kandydatów i pole narożników w px.

| Próbka | Kandydaci | Pole kandydatów | Pole narożników | Udział |
| --- | ---: | ---: | ---: | ---: |
| 1345 odstępów | 1803 | 46 972 771 | 5 189 372 | 11,05% |
| 18 odstępów ≥40 ms | 327 | 9 712 008 | 305 313 | 3,14% |
| 937–942 | 141 | 4 359 549 | 104 771 | 2,40% |

W najwolniejszym fragmencie to średnio 17 462 px na klatkę. Dla porównania
samo mieszanie z celem innym niż ONE obejmowało tam 3,57 mln px na klatkę.
Wynik dotyczy wszystkich zakwalifikowanych tekstur, bez przypisywania
całości do obiektu 1233. Zysk z tego wariantu wydaje się zbyt mały wobec
kosztu dodatkowych wierzchołków i ryzyka szwów. Pozostaje wyłącznie pomiar.
Nie wykonano porównania zrzutów gry dla przyciętej geometrii, bo nie powstała
taka wersja rysująca.

### Wcześniejszy Clear

Po wypełnieniu całego bufora w liście ICD `hwtri_clear` sprawdza, czy układ
jest wolny. Jeśli tak, `tgl_list_after_clear` przekazuje listę do zwykłego
`tgl_list_flush`. GPU może zacząć wypełnianie podczas przygotowywania
wierzchołków przez CPU. Gdy układ jest zajęty lub obszar ograniczony,
pozostaje dotychczasowe zbieranie listy. Ścieżka Blt przez HAL bez zmian.
Zachowano kolejność poleceń, sprawdzenie właściciela i działanie glFinish.
Przełącznik `earlyclear=0` przywraca poprzednie zachowanie.

Wyniki 640×480×16, okno, `dither=0`, `coverage=0`. Pliki lokalne w
`work/results/g5/corners/`. W pierwszej parze włączony wariant był pierwszy,
w drugiej kontrola była pierwsza. Wersja końcowa ma domyślnie `earlyclear=1`.

| Plik | earlyclear | fps | p99 w ms | ≥40 ms |
| --- | ---: | ---: | ---: | ---: |
| early1 | 1 | 44,7 | 41,5 | 17 |
| early0 | 0 | 44,0 | 41,9 | 17 |
| final0 | 0 | 44,1 | 42,0 | 18 |
| final1 | 1 | 44,6 | 41,6 | 17 |

W final1 wcześniejsze uruchomienie nastąpiło 1345 razy, bez przekroczeń
limitów. Różnica sumy 1345 odstępów w drugiej parze to 0,35 s, około
0,26 ms na klatkę. Poprawa jest niewielka i nie usuwa spadków przy efektach.
GLBENCH z przy `dither=1` dał dziewięć obrazów identycznych ze wzorcem
`work/results/g5/lazyfin/`. Zrzutów samego Quake 3 nie porównywano.
Po pomiarach przywrócono na Tecrze zastaną bibliotekę i INI.

## Próg wysyłania list AGP

Po wprowadzeniu wcześniejszego Clear powtórzono dobór progu `listkb`.
W tym pomiarze lista rosła, gdy GPU wykonywał poprzednią. Wszystkie przebiegi
to Quake 3 `demo001` w oknie 640×480×16, z `earlyclear=1`, `dither=0`
i `alphazero=1`. Zestawienie i profile są w `work/results/g5/dispatch/`.

| Próg | fps |
| ---: | ---: |
| 1 KB | 45,0 |
| 2 KB | 44,9 |
| 4 KB | 44,6–44,7 |
| 8 KB | 44,2 |

Próg 1 KB uruchamia listę częściej. W tym przebiegu ICD wysłał 9023 listy,
bez przekroczeń limitu oczekiwania. Przy 4 KB i po pominięciu dwóch końcowych
kopii 1×1 po prezentacji wynik wyniósł 44,7 fps. Powtórzenia z tymi kopiami
dały 44,6–44,7 fps. Zachowano obie kopie. Wypełnienie w Clear we wszystkich
przebiegach zachowywało swoje dodatkowe operacje.

W wersji końcowej stan 3D trafia do listy, gdy jest pierwszy trójkąt
do wysłania. Rezerwacja uwzględnia wtedy rozmiar bloku tekstur. Jeśli stan
jest już aktualny, potrzeba miejsca tylko na wierzchołki i komendę.
W oknie liczba bloków tekstur spadła ze 124 690 do 120 002 względem próby
1 KB z wcześniejszą emisją. Oba przebiegi dały 45,0 fps.

| Ustawienie 640×480×16 | 4 KB, wcześniejsza emisja | 1 KB, późniejsza emisja |
| --- | ---: | ---: |
| Okno | 44,6–44,7 fps | 45,0 fps |
| Pełny ekran | 47,4 fps | 47,8 fps |

Na pełnym ekranie p99 zmienił się z 38,5 do 38,4 ms, a liczba odstępów ≥40 ms
z 12 do 11. Dziewięć obrazów GLBENCH z ditheringiem zgadza się co do piksela
z poprzednim wzorcem. Porównanie obrazów obejmowało sceny GLBENCH.
Przy wyniku 47,8 fps w pełnym ekranie do 50 fps brakuje ok. 0,9 ms na klatkę.
Domyślny próg wynosi teraz 1 KB. Można przywrócić 4 KB wpisem `listkb=4`.
Po pomiarach przywrócono na Tecrze zastaną DLL i INI.

## Wycofane próby po progu 1 KB, śledzenie tekstur, dithering domyślnie wyłączony

Dwie próby zmierzone na pełnym ekranie 640×480 z `dither=0` (logi w
`work/results/g5/tnl/`), obie wycofane. Kod leży w `git stash` jako „G5:
eksperymenty cacheattrs i kickdraw”.

| Wariant | fps | przeliczanie stanu, µs/klatkę |
| --- | ---: | ---: |
| bez prób | 47,8 | 1177 |
| `cacheattrs`: zachowanie emitera wierzchołków Mesy przy tym samym układzie wejścia | 47,8 | 1129 |
| `kickdraw`: uruchomienie listy po partii trójkątów z mieszaniem pokrywającej ¼ ekranu | 47,9 | 1059 |
| obie naraz | demo nie ruszyło (639 klatek, gra zamknięta po menu, przyczyna do sprawdzenia) | — |

- `cacheattrs` oszczędza ok. 50 µs CPU na klatkę. W 640×480 ogranicza układ:
  procesor i tak czeka przy `glFinish` ok. 2,4 ms na klatkę (pewne, z profilu).
- `kickdraw` powtarza to, co robią rosnące listy z progiem 1 KB: co 1 KB ICD
  sprawdza, czy układ jest wolny, i wtedy uruchamia listę. Przyspiesza start
  najwyżej o 1 KB danych, 0,1 fps mieści się w rozrzucie (prawdopodobne).

**Błąd w śledzeniu tekstur (pewne, z kodu; od G4).** `list_flush` czeka na
bezczynność układu przed uruchomieniem listy, a to czekanie zwiększało licznik
bezczynności. Tekstury z właśnie uruchamianej listy miały zapisany stary licznik
i uchodziły za wolne, choć układ dopiero miał je czytać. Usunięcie albo
wyrzucenie takiej tekstury mogło podmienić ją w trakcie rysowania. W `demo001`
nie wystąpiło (0 wyrzuceń), groziło przy zmianie mapy lub braku pamięci karty.
Teraz tekstura dostaje numer listy (`tgl_list_epoch`, rośnie przy każdym
uruchomieniu), a za wolną uchodzi, gdy układ skończył wszystkie uruchomione
wcześniej listy (`tgl_done_epoch`, ustawiane po bezczynności). Nowy warunek
uznaje teksturę za zajętą wszędzie tam, gdzie stary, i dodatkowo w tym przypadku.

**Dithering domyślnie wyłączony (`dither=0`).** Quake 3 nie wyłącza
`GL_DITHER`, a `alphazero` działa tylko bez ditheringu sprzętowego. Pomiary G5
były i tak robione bez niego. Włącza go `dither=1` w `TRIDGL.INI`.

### Wyniki na Tecrze (13.12.2026, logi w `work/results/g5/epoch*` i `ew-*`, `ef*`)

Domyślna konfiguracja bez ditheringu, kontrola to `listkb=4` i `earlyclear=0`
(stan sprzed fb3696f i 9ec1f6e).

| 640×480×16 | domyślnie | kontrola |
| --- | ---: | ---: |
| okno, przebieg 1 | 44,9 fps | 44,0 fps |
| okno, przebieg 2 | 45,1 fps | 44,1 fps |
| pełny ekran | 47,8 fps | 46,8 fps |

Wczesny Clear i próg 1 KB dają ok. 1 fps (2%). Naprawa śledzenia tekstur nie
zmienia wyniku (47,8 fps na pełnym ekranie jak przed nią). Dziewięć obrazów
GLBENCH z zgadza się co do piksela ze wzorcem `work/results/g4b/vr1`. Bez
przekroczeń limitu oczekiwania na listy. Na Tecrze zostaje nowy `TRIDGL.DLL`,
`TRIDGL.INI` przywrócony.

## Gdzie jest granica: CPU czy układ (13.12.2026)

Logi w `work/results/g5/nokick*`, `nk-*`, `fin*-*`, `work/results/g5/dxt/`. Pełny ekran
640×480×16, `dither=0`.

| Przebieg | fps | ms/klatkę |
| --- | ---: | ---: |
| zwykły | 47,8–47,9 | 20,9 |
| `nokick=1`: cała praca CPU (gra, Mesa, ICD), listy bez wysyłania do układu | 59,6 | 16,8 |
| `glFinish` bez czekania na układ (próba `finish=0`, wycofana) | 47,9–48,0 | 20,9 |

- CPU z naszym ICD pozwala na ok. 60 fps (pewne). Tryb null z G0 (tylko gra i
  Mesa, okno) dawał 77,7 fps, więc ścieżka sprzętowa ICD kosztuje ok. 4 ms CPU
  na klatkę.
- Quake 3 woła `glFinish` przed każdym SwapBuffers. Bez czekania w `glFinish`
  czekanie przeniosło się do kopii na ekran (2,3 ms) i do wysyłania list
  (+2,2 ms), fps bez zmian. Układ pracuje więc ok. 21 ms na klatkę prawie bez
  przerwy i to on wyznacza tempo (pewne). Obrazy GLBENCH z `finish=0` bez różnic.
- `nokick=1` zostaje jako diagnostyka (obraz pusty).

**DXT1 w karcie (wycofane, kod w `git stash`).** ICD kodował tekstury 565
z mipmapami do DXT1 (własny koder: prostopadłościan barw, 35–38 dB na
gradientach). Na tym układzie teksturowanie DXT1 jest dwa razy wolniejsze:

| GLBENCH p, ms/klatkę (8 warstw) | 565 | DXT1 |
| --- | ---: | ---: |
| lin1 | 19,9 | 39,7 |
| tri1 | 28,9 | 49,0 |
| add | 26,9 | 40,9 |
| lin4mip | 14,9 | 14,8 |

Z teksturą DXT1 w jednostce 0 przy dwóch jednostkach układ się zawiesił
(lista pobrana, 0x2800 = 0x85488200, potrzebny twardy restart). Ustawienie
dla tej kombinacji nieznane (oryginał w G1 mierzony tylko z jedną jednostką).

**Pamięć podręczna tekstur (z GLBENCH p).** `lin4mip` rysuje poziom 64×64 mniej
więcej 1:1, `lin1` poziom 256×256 1:1. Ta sama liczba tekseli na piksel
kosztuje 1,41 ms na warstwę przy 64×64 i 2,03 ms przy 256×256, czyli duże
tekstury płacą ok. 30% za chybienia (prawdopodobne). Filtr dwuliniowy jest
darmowy (`near1` = `lin1`).

**Przybliżony budżet układu w klatce** (pole z `coverage=1`, cover1, średnio
na klatkę; koszt na piksel z GLBENCH p; bez odrzuceń przez Z, więc górne
oszacowanie):

| Grupa | tys. px | ns/px | ms |
| --- | ---: | ---: | ---: |
| świat, dwie tekstury, zapis Z | 542 | 14,5 | ok. 7,9 |
| mieszanie z celem innym niż ONE (dym, wybuchy) | 343 | ok. 10 | ok. 3,4 |
| mieszanie z celem ONE (w tym światła dynamiczne 16×16, DST_COLOR/ONE) | 201 | 12,6 | ok. 2,5 |
| jedna tekstura bez mieszania | 79 | ok. 8 | ok. 0,6 |
| ok. 2900 trójkątów, ustawienie ok. 0,4 µs | — | — | ok. 1,2 |

Największa pozycja to świat z mapami światła. Druga tekstura kosztuje tam
ok. 1,3 ms na warstwę ekranu.

## Układ tekstur w pamięci i tekstury w AGP (13.12.2026)

**Kafelki: brak.** Lock i Unlock oryginału (0xB00B405E, 0xB00B424E) nie przestawiają
tekseli; Unlock obsługuje tylko powierzchnie kompensacji ruchu (FOURCC MVCA, TDMC).
Aplikacja pisze teksturę wprost, więc układ czyta tekstury liniowo (pewne, z kodu).

**Położenie tekstury w rejestrach (z kodu oryginału, pewne co do kodowania).**
Obiekt tekstury ma pole flag: bit 0 = obszar „dual port” (adres od G+0x10D),
bit 1 = AGP (adres poziomu to adres AGP widziany przez układ, z opisu powierzchni
DirectDraw). Flagi idą do 0x2D0C bity 11–12 dla jednostki 0 i 0x2D04 bity 14–15
dla jednostki 1 (funkcje 0xB00C1350 i 0xB00C1650). Obszar „dual port” (FB + 16 MB,
opcje `ZDualPort`, `TDualPort`) działa tylko przy G+0x5E bit 3, który `.drv` ustawia
z bitu 3 rejestru GRB8 (1000:084D). Na Tecrze bit jest zgaszony (G+0x5E = 0x74E0),
więc to cecha sprzętu, której ta karta nie ma (prawdopodobne).

**Pomiar tekstur w AGP na oryginalnym D3D** (`D3DBENCH a`, pełny ekran 640×480,
logi w `work/results/g5/agp/`): HAL zgłasza 20 MB AGP na tekstury.

| Test | pamięć karty | AGP |
| --- | ---: | ---: |
| 3 filltex, 8 ekranów 1:1, 256×256 | 20,08 ms | 19,97 ms |
| 12 tex1, małe trójkąty z całą teksturą 256×256 bez mipmap | 10,01 ms | 8,37 ms |
| 19 mip, to samo z mipmapami | 3,34 ms | 3,36 ms |

AGP pomaga tylko przy pomniejszaniu bez mipmap (chybienia pamięci podręcznej).
Quake 3 używa mipmap, więc tekstur w AGP w ICD nie robimy (do 20.12.2026; od tego dnia AGP
jest zapasem po zapełnieniu pamięci karty, `agptex`, niżej). Przepustowość
teksturowania naszego ICD i oryginalnego D3D jest ta sama (GLBENCH lin1 19,87 ms,
D3DBENCH filltex 20,08 ms na 8 warstw).

## Przegląd kodu: optymalizacje, uproszczenia, kompilacja, asembler (13.12.2026)

Punkt wyjścia: w 640×480×16 granicą jest układ (ok. 21 ms pracy na klatkę), CPU
ok. 16,8 ms (`nokick`), klatka 20,9 ms. Szybszy kod CPU daje fps tylko tam, gdzie
granicą jest CPU (320×240, klatki z dużą pracą CPU); w 640×480 liczy się wyłącznie
praca układu.

### Optymalizacje

| Pomysł | Spodziewany zysk | Pewność |
| --- | --- | --- |
| Flip w pełnym ekranie zamiast kopii 640×480 silnikiem 2D (ok. 2,3 ms układu na klatkę według kosztu kopii z `DDTEST`; zmiana początku obrazu ok. 0,1 ms) | ok. 2,2 ms z 20,9, czyli ok. 52–53 fps zamiast 47,8; obraz bez zmian | prawdopodobne |
| Przeliczanie stanu (`update`): 118 razy na klatkę po ok. 9 µs, razem ok. 1,1 ms CPU | tylko CPU, w 320×240 do ok. 6% | do zmierzenia, co kosztuje |
| Szybka ścieżka pasków i wachlarzy (zapis wprost do listy, bez wywołania na trójkąt) | tylko CPU, kilka procent w 320×240 | prawdopodobne |
| Clear Z (jeden pełny na klatkę, ok. 0,7 ms układu) | bez zmiany obrazu nie do usunięcia (naprzemienny zakres Z w 16 bitach traci precyzję) | — |

Flip to jedyna duża pozycja bez zmiany obrazu. W oknie kopia zostaje. Ryzyka:
powrót obrazu Windows przy Alt+Tab, DOS, zamknięciu gry i gdy okno przestaje
zajmować cały ekran.

### Uproszczenia bez zmiany działania

- Kod wyłącznie diagnostyczny: pomiar narożników (`coverage=2`, `corners.h`, część
  `coverage.c`), `nokick`, statystyka uruchomień list liczona także bez `log=1`.
- Przełączniki rozstrzygnięte pomiarem i domyślnie włączone (`lazy`, `lclear`,
  `lpresent`, `earlyclear`, `vreuse`, `alphazero`): usunąć albo zostawić jako
  wyłączniki awaryjne.
- Trzy prawie identyczne pętle czekania na układ w `gl/hw.c` (`hw_wait`,
  `tgl_list_idle`, `xfer_wait`) do jednej funkcji; śledzenie zajętości dwóch
  odcinków listy upraszcza się, bo przed każdym uruchomieniem i tak czekamy na
  bezczynność.

Uproszczenia nie dają fps, zmniejszają ilość kodu do utrzymania.

### Kompilacja

Dziś `-O2 -march=pentium2 -mtune=pentium3`, liczby zmiennoprzecinkowe na x87.
Najgorętsze części Mesy (przekształcenia, test obcinania, kopiowanie wierzchołków)
to asembler SSE albo kod SSE generowany przy starcie (`t_vertex_sse.c`), więc flagi
ich nie dotyczą. Do sprawdzenia: `-march=pentium3 -mfpmath=sse` (Win98 SE zapisuje
rejestry SSE, Mesa ich już używa), `-O3`, LTO; PGO wymagałoby zbierania profilu na
Tecrze. Spodziewane kilka procent CPU, widoczne tylko w 320×240; wada: biblioteka
nie zadziała na procesorze bez SSE.

### Asembler

Nie warto. Tam, gdzie miałby sens, Mesa go już ma. Pętla trójkąta ICD to kilkadziesiąt
instrukcji i kopia 5–9 słów; kompilator robi to dobrze. Lepsza droga to szybka ścieżka
w C z tabeli optymalizacji.

### Kolejność

1. Flip w pełnym ekranie.
2. Flagi kompilatora: jedna kompilacja, pomiar w 320×240 i 640×480.
3. Pomiar składników `update` i ewentualnie szybka ścieżka pasków.
4. Uproszczenia po decyzji, co usunąć.

### Sprawdzenie na Tecrze (13.12.2026, logi w `work/results/g5/flip*`, `cc-*`, `upd-320*`)

| Próba | 640×480, pełny ekran | 320×240, okno |
| --- | ---: | ---: |
| obecny ICD (`-O2 -march=pentium2`) | 47,8 fps | 60,0 fps |
| Flip zamiast kopii (`flip=1`) | 47,8 fps | — |
| `-march=pentium3 -mfpmath=sse -mstackrealign` | 47,8 fps | 59,3 fps |
| to samo z `-O3` | 47,6 fps | 58,8 fps |

**Flip działa, ale nic nie daje** (1379 przełączeń bez przekroczeń limitów, czekanie
na przyjęcie zmiany 3 µs na klatkę). Kopia 640×480 nie leżała na ścieżce krytycznej:
układ wykonywał ją na początku następnej klatki, gdy i tak czekał na pierwsze trójkąty,
albo silnik 2D pracuje równolegle z 3D (prawdopodobne; to tłumaczyłoby też, że Clear
silnikiem 2D prawie nic nie kosztuje). Szacunek „2,3 ms układu” z `DDTEST` był poprawny
dla samego 2D, ale nie przekłada się na klatkę. Kod w `git stash` („Flip w pełnym
ekranie”); przy powrocie do niego trzeba wyłączać Flip także przy zamknięciu kontekstu
(teraz przy końcu procesu blok HAL-a był już zamknięty i przywrócenie ekranu robiła
dopiero zmiana trybu przez grę).

**Flagi kompilatora nie pomagają**, w 320×240 są nawet nieco gorsze. Najgorętszy kod
CPU to asembler i kod SSE Mesy, którego flagi nie dotyczą.

**Przeliczanie stanu:** z 1,06 ms na klatkę ok. 0,84 ms to sprawdzanie tekstur
(`eval_tex`: `hwtex_validate` i blok rejestrów), bufory 0,06, powody 0,06, rejestry 0,04
(pomiar cyklami w `update`, diagnostyka wycofana). Prawdopodobnie chybienia pamięci
podręcznej przy przeglądaniu poziomów tekstur przy każdej zmianie stanu. Pamiętanie
wyniku sprawdzenia do zmiany tekstury dałoby do ok. 0,8 ms CPU na klatkę, czyli do ok.
5% w 320×240; w 640×480 zysku nie należy się spodziewać.

**Wniosek:** w 640×480 granicą jest praca silnika 3D. CPU czeka na układ ok. 5 ms na
klatkę (`kickwait` 2,6 ms, `finish` 2,4 ms), a usunięcie pracy 2D (Flip) ani szybszy
kod CPU nie zmieniają wyniku. Bez zmiany obrazu zostaje jeszcze sprawdzenie, czy układ
wybiera poziom mipmapy tak jak OpenGL: gdyby brał poziom dokładniejszy, poprawka LOD
przybliżyłaby obraz do specyfikacji i zmniejszyła ruch tekstur. Pozostałe sposoby
zmniejszenia pracy 3D zmieniają obraz (próg alfa przy mieszaniu, przesunięcie LOD).

## HAL na ścieżce klatki OpenGL (13.12.2026, logi `work/results/g5/hal-q3*`, `wcspeed*`, `nowcread*`)

**Wywołania HAL-a w trakcie Quake 3** (`tecractl stats` po `demo001` w pełnym ekranie):
tylko tworzenie i niszczenie powierzchni tekstur oraz Lock/Unlock przy wczytywaniu
(po ok. 2140 razy, razem ok. 17 ms na cały przebieg). Żadnego callbacku na klatkę.
Licznik przejęć silnika przez ICD urósł o 188 w całym przebiegu, prawie wyłącznie przy
wczytywaniu. HAL nie stoi na ścieżce klatki OpenGL (pewne).

**Wejście ICD do silnika:** para enter/leave kosztuje teraz ok. 0,65 µs (w G2 0,13 µs),
bo przy każdym wejściu ICD czyta 0x2C04 (kolejka zapisów, G3). Przy 7 wejściach na
klatkę to ok. 5 µs, bez znaczenia.

**Pamięć buforów list AGP** (przydział mini-VDD przez HAL): zapis procesora 64 KB w
111 µs (588 MB/s; zwykła pamięć 44 µs), odczyt 16 KB w 980 µs (ok. 16 MB/s). Odwzorowanie
ma więc łączenie zapisów (pewne z pomiaru), co jest dobre dla budowy list, ale z listy nie
wolno czytać. Pętla trójkąta czytała z niej przy cieniowaniu płaskim i przesunięciu Z;
teraz liczy z wierzchołków źródłowych (obrazy `GLBENCH` identyczne, Quake 3 47,8 fps
bez zmian, bo te przypadki są rzadkie). Pomiar prędkości zapisu idzie do logu przy
otwarciu list (`log=1`).

**Wniosek:** wąskiego gardła w HAL-u dla OpenGL nie ma. Granica w 640×480 to praca
silnika 3D (sekcje wyżej).

## Wybór poziomu mipmapy (13.12.2026, `GLBENCH m`, logi `work/results/g5/mip/`, `lodfix*`)

Test `GLBENCH m`: tekstura 256×256, każdy poziom w innym jednolitym kolorze, prostokąty
o znanym pomniejszeniu (także różnym w poziomie i w pionie) i płaszczyzna w perspektywie;
odczyt koloru pokazuje wybrany poziom. Porównanie z regułą OpenGL dla `*_MIPMAP_NEAREST`
(poziom = round(log2 rho), rho = większa ze skal) i z rysowaniem programowym Mesy (`tri=0`).

| | progi przejścia 0→1 i 1→2 | prostokąty różne od GL | perspektywa: wiersze zmian poziomu (od dołu) |
| --- | --- | ---: | --- |
| Mesa programowo | 1,414 i 2,83 (jak GL) | 0 z 25 | 0:1 69:2 119:3 154:4 179:5 197:6 209:7 218:8 |
| układ | ok. 1,5 i 3,0 | 4 z 25 | 6:1 75:2 123:3 157:4 182:5 199:6 211:7 219:8 |
| układ z przesunięciem LOD +3/32 | jak GL | 0 z 25 | 0:1 69:2 119:3 155:4 180:5 197:6 210:7 219:8 |

Układ bierze większą ze skal (prostokąty niekwadratowe zgodne z GL poza tym samym
przesunięciem progu), ale log2 liczy z liniowym przybliżeniem mantysy: zaniża lambda
o 0–0,086, więc w wąskich przedziałach skal bierze dokładniejszy poziom niż GL (pewne
co do zachowania, przyczyna prawdopodobna). Filtry NEAREST i LINEAR dają te same progi.

**Poprawka w ICD (`lodfix=1`, domyślnie):** do przesunięcia LOD aplikacji dodajemy +3/32
przy `*_MIPMAP_NEAREST` (progi jak w GL) i +2/32 przy `*_MIPMAP_LINEAR` (najmniejszy
średni błąd wagi mieszania). Obraz zbliża się do reguły OpenGL; obrazy `GLBENCH z`
bez zmian (sceny testowe nie trafiają w przesunięte progi).

| Quake 3 `demo001`, 640×480×16 | lodfix=0 | lodfix=1 |
| --- | ---: | ---: |
| pełny ekran (dwa przebiegi) | 47,7 / 47,7 fps | 48,0 / 47,8 fps |
| okno | 44,9 fps | 45,1 fps |

Zysk mały (ok. 0,2 fps, na granicy rozrzutu), ale poprawka jest uzasadniona zgodnością
z OpenGL i zostaje domyślnie włączona.

## 1024×768 i światła dynamiczne (13.12.2026, logi `work/results/g5/x1024*`, `sq/`)

Quake 3 `demo001` w pełnym ekranie 1024×768×16: 22,7 fps (44 ms na klatkę), z `nokick=1`
(cała praca CPU, bez układu) 58,2 fps. Granicą jest wypełnianie pikseli przez układ, jeszcze
wyraźniej niż w 640×480. Profil pokrycia (`coverage=1`) w najwolniejszych klatkach: największe
pole mają światła dynamiczne (tekstura 1028, 16×16, `GL_CLAMP`, DST_COLOR/ONE, bez zapisu Z),
drugie dym (1233/1229, 64×64, SRC_ALPHA/ONE_MINUS_SRC_ALPHA). Wybuchy zapalają oba.

Pomiar pola wewnątrz kwadratu [0,1]² współrzędnych tekstury (diagnostyka, usunięta po
pomiarze): 47,6% pola trójkątów świateł leży poza kwadratem (w klatkach ≥ 40 ms 47,1%).
Tekstura światła ma czarny brzeg, a przy `GL_CLAMP` każdy fragment poza kwadratem ma RGB = 0;
przy DST_COLOR/ONE, ONE/ONE i SRC_ALPHA/ONE taki fragment nie zmienia celu.

**`sqclip=1` (domyślnie):** ICD obcina na CPU takie trójkąty do kwadratu tekstury (pewne
z kodu: s·rhw, t·rhw, x, y, z i rhw są liniowe w ekranie, obcięty wielokąt idzie jako
wachlarz z jednym nowym wierzchołkiem na trójkąt). Warunki: jedna jednostka tekstur,
mieszanie z celem ONE i źródłem ONE, DST_COLOR albo SRC_ALPHA, bez zapisu Z, bez ditheringu,
cieniowanie Gouraud, bez przesunięcia Z, `GL_CLAMP`/`GL_CLAMP_TO_EDGE` w obu osiach,
MODULATE/REPLACE (DECAL dla RGB), format inny niż GL_ALPHA, a brzeg wszystkich poziomów,
z których układ próbkuje, ma RGB = 0 (sprawdzane przy ładowaniu tekstury w `hwtex.c`).

Test `GLBENCH l`: podłoga z teksturą, potem światła 16×16 z testem Z `GL_EQUAL` jak w Quake 3.

| | bez sqclip | sqclip |
| --- | ---: | ---: |
| klatka z 25 światłami | 40,5 ms | 12,7 ms |
| piksele różne od obrazu bez sqclip (z 134 714 jasnych) | — | 20, 36, 80 (trzy tryby mieszania), każdy o jeden stopień koloru |

Kolor nowych wierzchołków liczony liniowo w ekranie daje mniej różnic niż z perspektywą
(32, 91, 181), więc układ prawdopodobnie interpoluje kolor liniowo w ekranie. Test Z
`GL_EQUAL` na nowych wierzchołkach nie gubi pikseli (brak dużych różnic). `GLBENCH z`:
9 obrazów identycznych ze wzorcem. Klatek Quake 3 nie porównywałem.

| Quake 3 `demo001`, pełny ekran | sqclip=0 | sqclip=1 |
| --- | ---: | ---: |
| 640×480×16 (dwa przebiegi) | 48,0 / 47,9 fps | 48,9 / 49,0 fps |
| 1024×768×16 | 22,7 fps | 23,4 fps |

W `demo001` obcięto 55 241 trójkątów (31 090 dodatkowych w wachlarzach), 1 782 pominięto
w całości. Zysk w grze jest mniejszy niż w teście, bo światła to tylko część pracy układu
w klatce; reszta wybuchów to dym i cząstki, których geometria pokrywa się z teksturą.

## Dym i krew: próg alfa (13.12.2026, opcja zmieniająca obraz, logi `work/results/g5/x1024-ac*`, `x1024-tc*`)

`alphacut=N` (domyślnie 0): przy mieszaniu SRC_ALPHA/ONE_MINUS_SRC_ALPHA albo SRC_ALPHA/ONE
na ścieżce `alphazero` (bez zapisu Z, bez testu alfa aplikacji, bez ditheringu):
- test alfa w układzie odrzuca też fragmenty z alfą ≤ N/255;
- przy jednej jednostce tekstur z alfą „kolor razy tekstura” albo samym kolorem (i bez
  tekstury) CPU pomija cały trójkąt, gdy alfa wszystkich trzech wierzchołków ≤ N.

Pominięty fragment zmieniłby cel najwyżej o N/255 różnicy kolorów. Dym i krew w Quake 3
zanikają przez alfę wierzchołków, więc drugi warunek łapie końcówki ich życia.

| Quake 3 `demo001`, 1024×768×16, pełny ekran | fps | pominiętych trójkątów |
| --- | ---: | ---: |
| `alphacut=0` | 23,4 | — |
| tylko test alfa w układzie, N = 8 / 16 / 32 | 23,5 / 23,6 / 23,7 | — |
| test alfa i pomijanie trójkątów, N = 8 | 23,7 | 3 117 |
| N = 16 | 23,9 | 5 254 |
| N = 32 | 24,4 | 11 404 |

Sam próg w układzie dał niewielki zysk. Pomijanie także całych trójkątów
dało w tej serii ok. 4% przy N = 32. Zmiany obrazu przy N = 16 i 32
nie były jeszcze oglądane.

**Korekta 16.12.2026.** W poprawionym `work/results/g5/diag/fill.txt`
9,60 ms dotyczy `addz` (odrzucenie przez Z), a 13,11 ms to `kolor`
bez tekstury. Dla alfa właściwsze są `addat` i `add`. Po odjęciu
`pusty` osiem warstw kosztuje 16,657 i 23,237 ms, czyli stosunek wynosi
ok. 72%. W obu przypadkach jest ONE/ONE bez Z, ale zmienia się również
MODULATE na REPLACE. Nie jest to pomiar kosztu odrzucenia cząstki w grze.
Zob. [analizę dużych efektów w 1024×768](14-opengl-mesa-i-koszt-klatki.md).

Decyzja (13.12.2026): `alphacut` zostaje jako opcja, domyślnie wyłączona (`alphacut=0`);
opis dla użytkownika w `docs/07`, sekcja „Opcje zmieniające obraz”.

## Przerwa po SwapBuffers i `lazyfinish` (14.12.2026)

Pomiar `TP_GAP` (od końca SwapBuffers do pierwszego Clear albo trójkąta następnej klatki,
bez klatek wczytywania): w Quake 3 `demo001` 640×480 w pełnym ekranie średnio 5,5 ms na
klatkę 20,4 ms (pewne). Gra liczy wtedy logikę i przygotowuje scenę, a układ ma tylko kopię
na ekran i wczesny Clear, potem stoi. Przyczyna: `glFinish` przed każdym SwapBuffers (Quake 3
woła go zawsze) czeka na koniec pracy układu, a wcześniej `glFlush` (wołany przez `glFinish`
i przez Mesę w SwapBuffers) czeka na koniec poprzedniej listy. Profil adresów uruchomień
pokazał to wprost: 2,4 ms na klatkę w `glFlush`, 1,9 ms w `glFinish`.

`lazyfinish=1` (opcja, domyślnie 0, opis w `docs/07`):
- `glFlush` i `glFinish` uruchamiają zapisaną listę tylko w bezczynny układ, bez czekania;
- kopia na ekran trafia do listy bez czekania;
- ICD jest najwyżej klatkę przed układem: gdy przy następnym SwapBuffers kopia poprzedniej
  klatki nie została jeszcze uruchomiona, ICD czeka (licznik „wstrzymań o klatkę”);
- po SwapBuffers listę przejmuje wątek (priorytet HIGHEST, `Sleep(1)` między odczytami
  stanu), który uruchamia ją, gdy układ stanie. Własność listy przechodzi przez jedną zmienną
  (`tgl_kq`, porównanie z zamianą); każde wejście do kodu list w wątku gry zabiera ją z
  powrotem (`tgl_list_take`), więc oba wątki nigdy nie piszą do listy naraz;
- przed zwolnieniem bufora okna i przed kopią przez Blt HAL-a ICD uruchamia zaległą listę i
  czeka na układ (Blt HAL-a czeka tylko na listy już uruchomione).

Wariant bez wątku (zaległa lista czeka na pierwszą listę następnej klatki) dał 51,2 fps, ale
ostatnia klatka programu, który przestaje rysować, mogłaby nie trafić na ekran, więc go nie
ma.

| Quake 3 `demo001` | `lazyfinish=0` | `lazyfinish=1` |
| --- | ---: | ---: |
| 640×480×16 pełny ekran | 48,9 | 57,0 (dwa przebiegi wcześniejszej wersji: 56,6 i 56,5) |
| 640×480×16 okno | 46,2 | 54,0 |
| 1024×768×16 pełny ekran | 23,4 | 23,6 |

Obrazy `GLBENCH z`: 9 z 9 identycznych ze wzorcem w obu ustawieniach. W pełnym ekranie
640×480 z `lazyfinish=1` wątek uruchomił listę w 721 z 1361 klatek, w pozostałych gra
zabrała ją z powrotem wcześniej; wstrzymań o klatkę 365, przekroczeń limitów czekania 0.
Pozostałe czekanie (ok. 1,3 ms na klatkę) to właśnie wstrzymania o klatkę: w cięższych
klatkach granicą jest znowu układ. W 1024×768 granicą jest wypełnianie, więc zysk jest
mały.

Odrzucone przy okazji: przedłużanie listy od razu o całe duże żądanie (zamiast o `listkb`)
bez zmiany (48,8 fps), wycofane.

## 1024×768: Flip zamiast kopii na ekran (14.12.2026)

Pomiar diagnostyczny (tymczasowy przełącznik, usunięty): Quake 3 `demo001` 1024×768×16 w
pełnym ekranie bez kopii na ekran (obraz stoi, liczy się tylko praca):

| | z kopią | bez kopii |
| --- | ---: | ---: |
| `lazyfinish=0` | 23,4 | 23,7 |
| `lazyfinish=1` | 23,6 | 27,2 |

Bez `lazyfinish` kopia mieści się w przerwie po SwapBuffers, w której układ i tak czeka. Z
`lazyfinish` układ pracuje bez przerw, a kopia 1024×768×16 (1,5 MB odczytu i 1,5 MB zapisu
silnikiem 2D) kosztuje go ok. 5,6 ms na klatkę (ok. 280 MB/s w każdą stronę, prawdopodobne).
W 640×480 Flip z 13.12 nic nie dał, bo wtedy (bez `lazyfinish`) kopia też szła w przerwie.

Flip z `git stash` przeniesiony na obecny kod jako opcja `flip=1` (domyślnie 0, opis w
`docs/07`). Zmiana względem wersji z 13.12: zapis 0x216C kończy listę klatki (bez
przedłużania), a znacznik czekania na przyjęcie zmiany (0x2120 bit 2) ustawia się przy
faktycznym uruchomieniu tej listy, także z wątku `lazyfinish`. Następna klatka idzie w nowej
liście, uruchamianej dopiero po przyjęciu zmiany, więc nigdy nie rysuje do bufora jeszcze
na ekranie. Przy `lazyfinish` zamknięta lista ogranicza też wyprzedzenie do jednej klatki.

| Quake 3 `demo001`, 16 bpp | domyślnie | `lazyfinish=1` | `flip=1` | `flip=1`, `lazyfinish=1` |
| --- | ---: | ---: | ---: | ---: |
| 1024×768 pełny ekran | 23,4 | 23,6 | 23,8 | 27,3 |
| 640×480 pełny ekran | 48,9 | 57,0 | — | 57,0 |
| 640×480 okno (Flip się nie włącza) | 46,2 | 54,0 | — | 53,8 |

Flipów 1379 na przebieg, przekroczeń limitów czekania 0, `GLBENCH z` 9 z 9 identycznych
ze wzorcem z `flip=1` i `lazyfinish=1` (okno, więc bez Flipa) i bez opcji. Czekanie na
przyjęcie zmiany: 15 µs na klatkę w 1024×768, 414 µs w 640×480 (tam CPU szybciej dochodzi do
następnej listy). W 640×480 granicą jest CPU, więc Flip nic nie zmienia.

## Potoki pikseli i koszt testu Z (14.12.2026)

Korekta według [opisu poprawki GLBENCH p](07-opengl.md) i
`tools/tecra/bench/glbench.c` (`f_fill`). Starszy `work/results/g5/glf_p.txt`
miał odwróconą kolejność Z. Wynik 319 Mpix/s obejmował siedem odrzuconych
warstw na osiem. Wycofujemy wniosek o 1,9 GB/s i szerokości szyny na tej podstawie.

Poniższe dane pochodzą z jednego poprawionego przebiegu
`work/results/g5/diag/fill.txt`, okno 640×480×16. Koszt warstwy to
(czas klatki − 3642 µs dla `pusty`) / 8. Dla `addz` liczymy badane fragmenty.

| Test | µs na warstwę | Mpix/s |
| --- | ---: | ---: |
| `kolor` bez tekstury i Z | 1183 | 260 |
| `z` bez tekstury, test i zapis Z, wszystkie przechodzą | 2494 | 123 |
| `near1` / `lin1` jedna tekstura 256×256, 1 teksel na piksel | 2031 / 2029 | 151 |
| `lin4mip` jedna tekstura, poziom 64×64 | 1553 | 198 |
| `lm` dwie tekstury bez Z | 3344 | 92 |
| `q3` dwie tekstury z testem i zapisem Z | 4446 | 69 |
| `q3add` jedna tekstura, mieszanie ONE/ONE, test Z | 3861 | 80 |
| `addz` jak wyżej, wszystko odrzucone przez Z | 744 | 413 |

- Przy zegarze do 166 MHz (założenie z docs/01) wynik `kolor` nadal wskazuje
  na więcej niż jeden piksel na takt. Zegara Tecry nie zmierzono.
- Dla dwóch tekstur włączenie Z podnosi koszt warstwy o 1,10 ms w 640×480.
  Przy pełnym pokryciu w 1024×768 odpowiadałoby to ok. 2,82 ms. To przeliczenie
  pola, bez uwzględnienia odrzuceń i różnic w lokalności odczytów.
- Odrzucenie przez Z jest znacznie tańsze od rysowania w teście `addz`.
  Przy ocenie overdraw trzeba oddzielić piksele już odrzucane od tych,
  które układ rysuje, a potem nadpisuje bliższą powierzchnią.
- Porównanie ustawień OpenGL sterownika TNT2 2.08 z wynikami na Tecrze
  zamieszczono niżej. Sam kod sterownika innej karty nie pozwala ustalić
  względnej przepustowości obu układów.

## Cel 35 fps w 1024×768 z zachowaniem efektów (14.12.2026)

Tecra 8200, Quake 3 Arena Demo 1.11, pełny ekran, RGB565/Z16, 1346 klatek
`demo001`, ICD z 01:24:49. Wariant odniesienia zachowuje `r_picmip 1`,
`GL_LINEAR_MIPMAP_NEAREST`, mapy światła, światła dynamiczne i cząstki.
W ICD `dither=0`, `sqclip=1`, `alphazero=1`, `alphacut=0`, `flip=1`,
`lazyfinish=1`. Ostatnia opcja zmienia semantykę glFinish, patrz docs/07.
Zmniejszenie szczegółowości, rozdzielczości renderowania lub usunięcie efektów
nie spełnia celu.

**Wynik odniesienia 27,3 fps**, tak samo jak wcześniejszy `x1024f11`.
Ostatnie 1345 odstępów SwapBuffers zajęło 49,37 s, średnio 36,71 ms.
Do 28,57 ms brakuje 8,14 ms (22,2% czasu). Na całym profilu trzeba odzyskać
10,94 s. Skrócenie tylko 68 najwolniejszych odstępów do budżetu dałoby 2,88 s.

### Co powoduje spadki

Zestawienie czasów z nowej serii i pól ze starszego `x1024-cov`. Pole w mln px
uwzględnia wielokrotne pokrycie przed sqclip, testami Z i alfa (`hw_tri`).
Grupy są rozłączne poza ostatnim wierszem. Dla każdej grupy porównujemy te same
indeksy we wszystkich przebiegach.

| Próbka | 2 tekstury bez mieszania | mieszanie dst=ONE | pozostałe mieszanie | czas odniesienia, ms | bez świateł dynamicznych, ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Szybsza połowa po wyrównaniu (671) | 1,32 | 0,18 | 0,29 | 28,48 | 27,79 |
| Środek (604) | 1,46 | 0,76 | 1,13 | 42,04 | 38,41 |
| Najwolniejsze 5% (68) | 1,48 | 1,64 | 4,19 | 70,94 | 64,38 |
| Fragment 937–942 profilu pokrycia | 1,44 | 0,47 | 9,11 | 96,11 | 95,88 |

Przesunięcie o dwa odstępy jest oszacowaniem. Przy `lazyfinish` CPU czeka
na wcześniejsze listy. W zakresie 0–4 najsilniejsza korelacja pola z czasem
wypada przy +2 we wszystkich trzech kolumnach (0,25 / 0,61 / 0,87).
Bez przesunięcia ostatnia korelacja wynosi 0,82, a czasy fragmentu 95,50
i 94,91 ms. Wniosek nie zależy od dokładnego przesunięcia. Brakuje bezpośredniego
pomiaru czasu GPU poszczególnych warstw.

W tym fragmencie sam obiekt GL 1233 (64×64, SRC_ALPHA/ONE_MINUS_SRC_ALPHA)
odpowiada za 48,83 mln px w sześciu klatkach, średnio 10,35 powierzchni ekranu.
To pasuje do dużych nakładających się sprite’ów. Numer obiektu nie rozstrzyga,
czy to krew, dym czy inny efekt. Powiązanie z konkretną teksturą wymaga np.
porównania sum kontrolnych po konwersji do formatu ICD. Z kolei przy zwykłych
klatkach stale pozostaje ok. 1,3–1,5 mln px świata z dwiema teksturami.

W `goal35-ref` widać 19,40 ms w Clear, 19,39 ms w kickwait i 19,32 ms
w xferwait. To zagnieżdżone czasy czekania na listę, w profilu całego procesu
łącznie z wczytywaniem. Samo kasowanie Z nie kosztuje na tej podstawie 19 ms.
Szczyt tekstur 6580 KB, usunięć i braków pamięci 0, texload 45 µs.
Nie widać powodu, by zwiększać stertę lub przenosić tekstury do AGP.

**Uzupełnienie (20.12.2026): dotyczy tylko `r_picmip 1`.** Przy najwyższym detalu tekstur
(`r_picmip 0`) tekstury Quake 3 nie mieszczą się w pamięci karty i ICD w trakcie gry usuwa
i ponownie wczytuje tekstury (`demo001`, `log=1`, logi `work/results/q3/pm*`):

| Ustawienie | fps | Szczyt tekstur | Wczytane poziomy | Usunięć | texload |
| --- | ---: | ---: | ---: | ---: | ---: |
| 640×480 okno, `r_picmip 1` | 48,5 | 6580 KB | 6556 KB | 0 | 121 µs/klatkę |
| 640×480 okno, `r_picmip 0` | 44,3 | 13148 KB | 40279 KB | 509 | 515 µs/klatkę |
| 1024×768 pełny ekran, `r_picmip 1` | 24,8 | 6580 KB | 6556 KB | 0 | 118 µs/klatkę |
| 1024×768 pełny ekran, `r_picmip 0` | 22,5 | 11276 KB | 44242 KB | 623 | 572 µs/klatkę |

W 1024×768 klatka jest dłuższa o 5,5 ms. Wczytywanie i czekanie na układ przed usunięciem
(`sync` 235 µs/klatkę) to z tego ok. 0,7 ms. Resztę daje najpewniej samo próbkowanie
większych tekstur. Szczyt jest granicą wolnej pamięci karty, nie potrzebą gry.

**Tekstury w AGP jako zapas (`agptex=1`, domyślnie, 20.12.2026).** Gdy w pamięci karty
brak miejsca, `hwtex.c` tworzy wszystkie poziomy tekstury jako powierzchnię DirectDraw
w stercie AGP (`DDSCAPS_NONLOCALVIDMEM`); usuwa inne tekstury dopiero, gdy i tam brak miejsca.
Układ dostaje to, co oryginalny HAL (z kodu, pewne): w rejestrach adresów poziomów adres
fizyczny AGP powierzchni (`fpPhysicalVidMem`, na Tecrze od F0C00000), a w polu pamięci
tekstury wartość 2: jednostka 0 w 0x2D0C bity 11–12, jednostka 1 w 0x2D04 bity 14–15
(argumenty jednostki 0 w 0x2D04 kończą się na bicie 13). Lock zwraca alias sterty AGP
(np. 88B5E000 przy `fpVidMem` D121E000), jak dla pamięci karty; zgodność aliasu sprawdza
zapis i odczyt. Kopia 2D w liście (`texstage`) zostaje tylko dla tekstur w karcie.

- GLBENCH `z` z `agptex=2` (diagnoza: najpierw AGP, obie tekstury w AGP): wszystkie
  9 obrazów identyczne ze wzorcem (`work/results/glbz/agptex2b`).
- Quake 3 `demo001`, `r_picmip 0` (logi `work/results/q3/pm0a*`, `pm0b*`):

| Ustawienie | bez agptex | agptex=1 | Usunięć | W AGP (szczyt) | Wczytane poziomy |
| --- | ---: | ---: | ---: | ---: | ---: |
| 640×480 okno | 44,3 fps | 46,6 fps | 509 → 0 | 6310 KB, 178 tekstur | 40279 → 19435 KB |
| 1024×768 pełny ekran | 22,5 fps | 23,4 fps (dwa przebiegi) | 623 → 0 | 8182 KB, 196 tekstur | 44242 → 19435 KB |

- `r_picmip 1` bez zmian (AGP nieużywane): 640×480 okno 48,3 fps (wcześniej 48,5),
  1024×768 24,8 fps (24,8).
- Zysk +4–5 % jest większy od szacunku z kosztu wczytywania (ok. 0,7 ms na klatkę), bo
  znika też czekanie na układ przed każdym usunięciem. Próbkowanie z AGP przy mipmapach
  nie jest wolniejsze (pomiar D3D wyżej). Wczytywanie do AGP z `agpwc=1` (docs/33, D7)
  ok. 540 MB/s; bez `agpwc` ok. 65 MB/s, ale tylko raz na teksturę.
W NV4OGL 2.08 sprawdzono zapis domyślnych wartości CmdBufSizeWords i
CmdBufMinWords (65536 i 2432 słowa) oraz obu flag prezentacji (0).
Wartość rejestru nie dowodzi, jak często sterownik wysyła listy podczas gry.
Na Tecrze już uzyskano 27,2 fps bez prezentacji i 27,3 z Flipem.

### Próby diagnostyczne

Każdy wiersz to oddzielny przebieg na Tecrze. FPS z konsoli gry, percentyle
z ostatnich 1345 odstępów. Poza pierwszym wszystkie zmieniają obraz.

| Plik goal35-… | Zmiana względem odniesienia | fps | p50 ms | p95 ms | p99 ms |
| --- | --- | ---: | ---: | ---: | ---: |
| ref | brak | 27,3 | 34,1 | 57,0 | 79,4 |
| dl0 | r_dynamiclight 0 | 29,1 | 31,8 | 51,8 | 73,5 |
| p2 | r_picmip 2 | 29,1 | 31,5 | 54,7 | 77,8 |
| vl | r_vertexLight 1 | 31,9 | 29,0 | 48,3 | 70,0 |
| a32 | alphacut=32 | 28,6 | 33,2 | 50,4 | 77,4 |
| a64 | alphacut=64 | 29,3 | 32,5 | 49,0 | 75,7 |
| vp32 | r_vertexLight 1, r_picmip 2, alphacut=32 | 35,5 | 26,4 | 40,9 | 66,3 |

W `vl` liczba trójkątów obciętych przez sqclip spadła z 55 241 do zera.
Zmieniła się też geometria, więc zysków z `vl` i `dl0` nie sumujemy.
`vp32` odrzucony z powodu utraty detali i efektów. Nie wykonano porównania
zrzutów. Po obu seriach przywrócono zastany INI z `zalways=1`.

Odtworzenie analizy lokalnych logów z katalogu repozytorium (zsh lub bash).
Pierwszy log po profilu pokrycia wyznacza grupy. Porównywać tylko pełne przebiegi
tego samego dema w tym samym trybie. Narzędzie nie sprawdza konsoli gry.

```sh
python3 -I tools/tecra/frametimes.py --last 1345 work/results/q3/goal35-{ref,dl0,p2,vl,a32,a64,vp32}.tridgl
python3 -I tools/tecra/q3/impact.py --lag 2 work/results/g5/x1024-cov.tridgl work/results/q3/goal35-{ref,dl0,p2,vl,a32,a64,vp32}.tridgl
python3 -I tools/tecra/glcoverage.py work/results/g5/x1024-cov.tridgl --last 1345 --range 937 942
```

### Propozycje bez obcinania detali

1. **Świat i Z, priorytet dla średniej.** Zarejestrować w RAM trójkąty
   nieprzezroczyste po TNL, scissor, funkcję i zapis Z, Clear oraz granice
   między stanami. Odtworzyć poza Tecrą test Z16 i policzyć osobno odrzucenia
   oraz udane zapisy później zakryte. Z `q3` wychodzi 14,47 ns/fragment
   dla dwóch tekstur z Z. Nawet przy zerowym koszcie odrzucenia potrzeba
   usunąć ok. 562 tys. takich zapisów na klatkę, by samym tym sposobem
   odzyskać 8,14 ms. To ok. 41% pola dwuteksturowego. Zweryfikować próbą
   `q3` z wymuszonym odrzuceniem przez Z. `addz` ma inny stan.
   Jeżeli jest zapas, zbadać rysowanie bliższych powierzchni najpierw
   wewnątrz grup z testem i zapisem Z bez mieszania, testu alfa, szablonu
   i offsetu. Zachować kolejność przy możliwych remisach Z16 oraz wszystkie
   granice zależności. Nie sortować efektów przezroczystych.
2. **Cząstki, priorytet dla spadków.** W `hwtex.c` przy ładowaniu poziomu
   policzyć maskę bloków 4×4 z alfą dokładnie zero. Uwzględnić zasięg filtra,
   zawijanie i wszystkie poziomy, które mogą być próbkowane. Dla dużych
   sprite’ów w `hw_tri` zmierzyć pole pustych pasów także wewnątrz UV,
   poza narożnikami badanymi w `corners.h`. Najpierw tylko liczniki.
   Ograniczyć próbę do warunków `alphazero` i kombinerów zachowujących zero
   tekstury. Poprzedni warunek `!t[0].bias` odrzuci również część tekstur
   z włączonym lodfix. Uwzględnić faktyczny bias przy wyborze poziomu.
   W lokalnym pakiecie gry dla `smokepuff3.tga` po redukcji 128→64
   (maksimum alfa z 2×2) 23% bloków 4×4 ma same zera z marginesem jednego
   teksela i zawijaniem. Dla `blood_spurt.tga` 64→32 wychodzi 0%.
   To test danych źródłowych, nie prognoza oszczędności w grze. Duże
   wielokąty mogą pokazywać tylko nieprzezroczysty środek tekstury.
3. **Koszt stały.** W `hwtri_clear` zliczyć pole wypełnień osobno dla
   koloru i Z oraz liczbę wywołań bez rysowania pomiędzy nimi. 5471
   sprzętowych Clear na 1379 prezentacji nie oznacza czterech pełnych
   ekranów. Łączyć tylko nadpisania tego samego bufora bez pośredniego
   odczytu, rysowania ani synchronizacji.

Każdą zmianę ocenić na tych samych ustawieniach co `ref`, z kontrolą p95,
p99, średniej i obrazów GLBENCH z oraz klatek gry z dymem, rozbryzgami
i światłami. Do pomiaru czasu wyłączyć zrzuty i profilowanie geometrii.

## Z16 i wielokrotne pokrycie na Tecrze (14.12.2026)

Profil `coverage=3` rozszerza `coverage=1` o próbki głębokości w RAM.
Wynik z `goal35-od` to 27,3 fps, przy `flip=1;lazyfinish=1;dither=0`
i pełnych efektach. Wnioski o czasach opieramy na przebiegu bez profilera.
GLBENCH z przy `coverage=3;dither=0` dał 9 obrazów zgodnych z vr1
(`work/results/glbz/goal35od0`). Wstępny test z włączonym ditheringiem dał
różnice w siedmiu obrazach. Dalsze testy wyłącznie z `dither=0`.

```sh
python3 -I tools/tecra/glcoverage.py work/results/q3/goal35-od.tridgl --last 1345 --range 937 942
cc -std=c99 -Wall -Wextra -Werror tools/tecra/tests/overdraw.c -o /tmp/overdraw && /tmp/overdraw
```

| Średnio na klatkę, tys. px | 1345 odstępów | 937–942 |
| --- | ---: | ---: |
| Clear Z (pole prostokątów) | 809,8 | 833,9 |
| Powtórny Clear Z bez pośredniego użycia próbki | 0,6 | 5,3 |
| Dwie tekstury bez mieszania, zapis Z | 1387,6 | 1442,7 |
| Z tego odrzucone przez Z | 266,8 | 197,7 |
| Zapis zastąpiony bliższą powierzchnią z tej grupy | 325,2 | 450,8 |
| Zapis przy równej głębokości w tej grupie | 5,7 | 6,2 |
| Mieszanie z dst innym niż ONE | 866,3 | 9115,4 |
| Z tego odrzucone przez Z | 157,1 | 2105,6 |
| Zbadana alfa tekstury po zdanym Z | 174,9 | 1711,2 |
| Z tego cztery teksele z alfą zero | 83,6 | 668,9 |

`gl/overdraw.h` modeluje Z w środkach pikseli co 16 px na obu osiach,
zmienia fazę co klatkę, mnoży liczbę próbek przez 256 przy analizie.
Obsługuje bufor do 2048×2048. Zakłada początkowe Z=1, uwzględnia prostokąt
scissor, funkcję i maskę Z oraz Clear. Ograniczenia modelu to zaokrąglenia
Z16, wspólne krawędzie, pominięcie szablonu, przesunięcia głębokości
i testu alfa. Zapisy z offsetem lub testem alfa obejmowały ok. 1,5 tys. px
na klatkę. Przy próbie alfa badamy tylko wnętrze poziomu bazowego RGBA4444
przy równym 1/w. Nie odtwarzamy wyboru mipmapy. Nie wolno używać samych
wyników symulacji do pomijania geometrii.

**Decyzje.** Powtórne Clear można odłożyć. Choć jest ich 4,07 na klatkę,
łącznie pokrywają 1,03 ekranu. Zmiana kolejności świata zamienia zapis
w test Z. Dla 325 tys. nadpisań nawet przy darmowym odrzuceniu i koszcie
14,47 ns/px z GLBENCH q3 dawałoby to ok. 4,7 ms. To skala dla tej grupy,
bez kosztu sortowania i przy założeniu, że wszystkie te pary można odwrócić.
Pozostaje ponad 3,4 ms do odzyskania innymi metodami. W segmencie 937–942
warto policzyć przezroczystość także dla zmiennego 1/w, bo próbka alfa
obejmuje tylko ok. 24% przechodzącego pola tej grupy.

### Poprawka powrotu na pulpit

Przed poprawką `goal35-od` kończył proces, ale po 1379 Flipach monitor
nadal pokazywał bufor B. W `work/goal35prof/screen1.txt` ENGTEST a
odczytał 0x216C = 0x061C0C00. Przy ostatnim `tgl_hw_close` funkcja
`map_close` zerowała wskaźnik MMIO przed wywołaniem `tgl_surf_flip_off`
z DLL_PROCESS_DETACH. W konsekwencji ustawienie początku obrazu i powrót CR51
nie mogły się udać. Teraz ostatni kontekst wyłącza Flip przed oddaniem DirectDraw
i MMIO. Log zapisuje błędy przywracania.

Przed powtórką przełączenie trybu GLBENCH fk z `flip=0` przywróciło
0x06000000 (`screen2.txt`). Po poprawce `goal35-exit` osiągnął 27,3 fps
przy 1379 Flipach, bez przekroczeń limitów. Log potwierdza wyłączenie Flipa
przed zamknięciem sprzętu. ENGTEST a zaraz po wyjściu potwierdził 0x06000000
(`screen3.txt`). Kopia poprzedniego ICD w `work/goal35prof/before.dll`.

## Kolejność rysowania świata (14.12.2026)

Wersja pomiarowa w `work/order` zebrała po TNL pozycje XYZ, stan Z,
scissor, numery wywołań i tekstur oraz Clear z 43 klatek `demo001`
(`q35-trace`, co 32 prezentacje oraz klatka 974, 130 888 rekordów).
Symulacja na hoście dla 1024×768 liczyła próbki na całym ekranie.
Porównanie dotyczy identyfikatora zwycięskiego trójkąta po grupie, bez
modelowania koloru, zaokrągleń układu i reguły wspólnej krawędzi.

| Kolejność dwuteksturowych powierzchni z zapisem Z | Zapisy/klatkę | Różne próbki/klatkę | Grupy/klatkę |
| --- | ---: | ---: | ---: |
| Gra | 1 129 607 | 0 | 35,6 |
| Bliższe najpierw wewnątrz jednego wywołania, z kontrolą zależności | 1 121 430 | 0 | 35,6 |
| Całe wywołania z kontrolą zależności | 1 022 483 | 0 | 35,6 |
| Pojedyncze trójkąty z kontrolą zależności | 993 516 | 0 | 115,7 |
| Całe wywołania bez kontroli zależności | 993 705 | 84 | 35,6 |

Wybrano całe wywołania. `frontsort=1` dopuszcza grupy trójkątów z dwiema
teksturami, RGB565/Z16, pełną maską koloru, LEQUAL i zapisem Z. Wyklucza
mieszanie, test alfa, offset, szablon i tryby krawędziowe. Przy przenoszeniu
grupy w przód listy zatrzymujemy się na pierwszej wcześniejszej grupie, dla
której mogą nakładać się wszystkie trzy przedziały X, Y, Z. Zapas 2 px
i 3 jednostki Z16 to margines doświadczalny. Każda grupa zaczyna się pełnym
stanem i od nowa ustawia gniazda wierzchołków. Remisy i efekty zachowują
kolejność w modelu. Test relacji i permutacji na hoście w `tools/tecra/tests/front.c`.

Wyniki na Tecrze przy 1024×768, `dither=0;flip=1;lazyfinish=1`, pełne efekty.
`frametimes.py --last 1345` pomija ładowanie gry.

| Przebieg | fps | s | p50 ms | p95 ms | p99 ms | klatki ≥40 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| goal35-exit | 27,3 | 49,36 | 34,1 | 57,2 | 78,9 | 393 |
| q35-sort, prototyp z kopią całej listy | 27,9 | 48,31 | 33,0 | 57,2 | 78,0 | 371 |
| q35-front, bufor tylko dla sortowanych grup | 27,9 | 48,23 | 32,8 | 57,1 | 78,2 | 366 |

W `q35-front` przesunięto 22 979 z 48 913 grup. Limitów oczekiwania 0.
Rezerwacja dotyczy bieżącej listy AGP. W RAM jest do 128 KiB i 96 grup.
Zmiana celu, przerwa w ciągłości komend, brak miejsca lub wysłanie listy
kończy serię. Kopia do AGP następuje przed opróżnieniem buforów WC.
Zysk dotyczy głównie typowych klatek. Do osiągnięcia 35 fps nadal potrzeba
ok. 7,29 ms na klatkę.

### Kontrola płynności i obrazu

GLBENCH z z wyłączonym ditheringiem dał 9/9 zgodnych obrazów w obu wersjach
(`q35sort`, `q35front`). Tymczasowy pomiar pełnych sum kontrolnych obrazu
w grze co 48 klatek i w sześciu klatkach efektów powodował widoczne pauzy.
Wersje `q35-hash0/1` z odczytem VRAM zajęły 60,3 i 59,3 s. Odczyt i synchronizacja
wydłużały typowy przebieg o ok. 11 s. Z 34 sum kontrolnych prototypu dwie
były zgodne. Sam skrót nie mówi, ile pikseli różni się między przebiegami.
W `q35-front` nie ma odczytów obrazu. Maksymalny odstęp w demie to 98,9 ms.

Kontrola kolejki 128 KiB w osobnym tymczasowym ICD pobierała po zakończeniu
listy Flipa 512 par pikseli RGB565 na klatkę z siatki 32×16 ze zmienną fazą.
Porównano ostatnie 1346 prezentacji, czyli 1 378 304 próbki na parę.
W `q35-grid0` i `q35-grid2` sortowanie wyłączone, w `q35-grid1` włączone.
Odczyt wydłużał całe demo o około 0,5 s. Zestawienie dotyczy próbek,
nie wszystkich pikseli. Odczyty występują tylko w lokalnym ICD diagnostycznym.

| Para | Łącznie różnic | W lewym górnym obszarze 256×96 | Poza nim |
| --- | ---: | ---: | ---: |
| 0–2, powtórzenie kontrolne | 43 | 7 | 36 |
| 0–1 | 208 | 161 | 47 |
| 2–1 | 211 | 168 | 43 |

W sześciu klatkach efektów (indeksy prezentacji 971–976, od zera)
dla pary 0–1 zgodne wszystkie 6144 próbki. Różnice przy górnej krawędzi
mogą pochodzić od czasu wyświetlania komunikatów gry, czego nie zweryfikowano.
Porównanie nie dowodzi identyczności obrazu. `frontsort` domyślnie wyłączony.

### Modele i nakładanie efektów, 14.12.2026

W śladzie 43 klatek grupa z jedną teksturą, zapisem Z i bez mieszania
(stan 106) ma 45 252 trójkąty. Obejmuje m.in. modele. ICD nie zna liczby
postaci, jedna postać może mieć kilka tekstur, a kilka postaci używać tej
samej. Dla każdej klatki śladu o numerze f porównano ten stan z odstępem
f − 34 + 2 w ostatnich 1345 odstępach q35-aclip. Przesunięcie o dwa
odstępy odpowiada maksimum korelacji czasu z polem efektów w całym demie.

| f | Trójkąty grupy | Różne tekstury grupy | Czas [ms] |
| ---: | ---: | ---: | ---: |
| 160 | 2019 | 22 | 32,73 |
| 448 | 1794 | 18 | 30,07 |
| 974 | 1253 | 13 | 96,48 |

Korelacja z czasem wynosi 0,33 dla liczby trójkątów i 0,09 dla liczby
tekstur. Próba jest mała. W q35-aclip szczyt pamięci tekstur wyniósł
6580 KiB, bez usunięć i braków miejsca. W symulacji Z16 co drugi piksel
z 208 tys. px tej grupy na klatkę przechodzi 154,3 tys. Rozszerzenie
sortowania całych wywołań o tę grupę zmienia wynik o zaledwie 102 px
na klatkę. Nie rozszerzono frontsort. To nie rozstrzyga kosztu animacji
modeli po stronie gry.

### Obcinanie dużych efektów do niezerowej alfy

W tymczasowym q35-persp z interpolacją UV przez 1/w, wśród 866 tys. px
mieszania z celem innym niż ONE test Z odrzuca ok. 157 tys. Dla 618 tys.
sprawdzono cztery sąsiednie teksele poziomu bazowego, z czego ok. 266 tys.
miało wszystkie cztery alfy zerowe. Dla odstępów 937–942 odpowiednio
9115, 2106, 6657 i 2544 tys. px. To oszacowanie na siatce z krokiem 16,
bez symulacji wyboru mipmap. Zwykłe coverage=3 sprawdza alfę tylko przy
jednakowym 1/w. Tekstura 1233 odpowiada za 48,83 Mpix pola w tych sześciu
klatkach. Pole obejmuje też fragmenty później odrzucone przez Z.

Opcja alphaclip=1 wyznacza przy ładowaniu kwadratowej tekstury RGBA4444
cztery brzegi i cztery przekątne otoczki niezerowej alfy. Obcina trójkąty
od 4096 px na CPU, przed rasteryzacją. Uwzględnia perspektywę i margines
filtracji. Przy mipmapach wymaga ograniczenia pochodnych UV do 0,5 teksela
na piksel i przesunięcia LOD do 3/32. Działa tylko w warunkach alphazero,
bez zmiany progu alfa. Nowe krawędzie i interpolacja mogą zmienić wynik
zaokrągleń. Wariant 2 zawęża obrys do pól siatki 16×16 przecinających
zakres UV trójkąta, z uwzględnieniem zawijania brzegów.

| Wersja przy dither=0, flip=1 i lazyfinish=1 | FPS | 1345 odstępów [s] | p95 [ms] | 68 wolnych [ms] | 937–942 z przesunięciem +2 [ms] |
| --- | ---: | ---: | ---: | ---: | ---: |
| goal35-exit | 27,3 | 49,36 | 57,2 | 70,94 | 96,02 |
| q35-front, frontsort=1 | 27,9 | 48,23 | 57,1 | 70,42 | 94,79 |
| q35-aclip, dodatkowo alphaclip=1 | 28,2 | 47,72 | 56,2 | 68,98 | 94,51 |
| q35-ac2, prototyp z lokalną siatką | 28,2 | 47,72 | 56,1 | 68,92 | 94,20 |

Grupę 68 odstępów wybrano raz na podstawie goal35-exit.
W q35-aclip przycięto 15 273 trójkąty, pominięto 592, dodano 28 829.
Usunięto prototyp z lokalną siatką, bo nie skrócił czasu dema.
W GLBENCH z uzyskano 9 zgodnych obrazów, ale obcinanie alfa nie
zostało w nim użyte. W osobnej kontroli gry q35-grid1 i q35-grid3
(frontsort w obu, alphaclip tylko w drugim) różniło się 147 z 1 378 304
próbek RGB565, w tym 82 poza lewym górnym obszarem 256×96.
Maksymalna różnica pojedynczego kanału przekroczyła 150/255.
To nie gwarantuje zgodności całego obrazu. Pozostawiono opcję wyłączoną.

### Dalsze zmiany lokalne po q35-aclip, bez wyniku FPS

- Dla modeli i świata hwtex przechowuje zakodowane wymiary, skalę,
  adresy i odstępy wierszy w obiekcie tekstury. Aktualizacja przy
  przydziale i odtworzeniu przez DirectDraw. Przy zmianie stanu odpada
  kopiowanie tablic poziomów do każdej jednostki, obliczanie logarytmów
  i dzielenie przy budowie rejestrów 0x2DD4 i 0x2DD8. Pozostają bieżące
  filtry, bias, łączenie kolorów i wybór gniazd. Lokalny test różnicowy
  starej i nowej funkcji build_tex_block dał identyczne słowa dla 22 464
  kombinacji wymiarów i liczby poziomów obu jednostek.
- sqclip=2 wyznacza obrys na podstawie RGB, bez użycia alfy. Tylko przy
  czarnych brzegach, CLAMP, bez mipmap, dla tekstur 16-bitowych 8–64
  i pola od 4096 px. Mniejsze trójkąty zachowują obcięcie do kwadratu.
  Przy nieaktywnym sqclip nie skanujemy RGB. Domyślne sqclip=1.
- Wspólny algorytm obcinania liczy odległość od każdej płaszczyzny raz
  na wierzchołek. Pomija powtórne przecięcie w wierzchołku leżącym na
  granicy. Wylicza przecięcia od wewnątrz niezależnie od kierunku krawędzi.
  Zmiana dotyczy także sqclip=1, wymaga ponownej kontroli obrazu na sprzęcie.
  Testy lokalne w tools/tecra/tests/texlayout.c, alphaclip.c i clipplane.c.

## Flip w Serious Samie (20.12.2026)

Serious Sam: The First Encounter Demo (`tools/tecra/ss/ssrun.sh`, 80 s intro i dem, 640×480)
mrugał z `flip=1` i `lazyfinish=1` (logo przy wygaszaniu, potem scena z postacią i napisem).
Przyczyny ustalone pomiarem (pewne):

1. **Zapis 0x216C w liście** zmieniał ekran, zanim układ dorysował koniec klatki. Teraz zmianę
   początku obrazu robi procesor przez MMIO po bezczynności układu, przed następną listą
   (`flip_commit` w `list_idle` i w wątku list, `gl/hw.c`).
2. **Bufor ekranu Windows jako bufor Flipu** dawał przebłyski obcego obrazu (GDI rysuje do niego).
   Flip działa między dwoma własnymi powierzchniami: B (bufor koloru programu) i A (nowa).
3. **Gra nie czyści koloru**, a klatki intro (pierwsze ok. 75) rysuje z mieszaniem na poprzedniej.
   Flip dopiero po trzech pełnych klatkach z rzędu (Clear koloru albo trójkąty nieprzezroczyste
   o polu ≥ ekran), wcześniej kopia na pokazywany bufor; przy wejściu we Flip drugi bufor
   dostaje kopię klatki.
4. **Pusta lista w miejscu Flipu.** Gdy koniec klatki uruchomił już `glFinish` albo wątek list,
   `list_flush` wracał od razu i Flip przechodził na listę następnej klatki: jej początek rysował
   do bufora jeszcze pokazywanego. Diagnostyka (próbki pokazywanego bufora i przegląd słów każdej
   listy) dała 18 list z celem 0x2C50 = pokazywany bufor, każda ok. 10 ms przed jedną z 18 zmian
   pokazywanego bufora. Po poprawce (Flip od razu oczekujący) 0 i 0, mrugania brak.
5. **Wątek list czekał na Flip w pętli z `Sleep(0)`** przy najwyższym priorytecie; w Windows 98
   gra stała wtedy do końca klatki w układzie. `Sleep(1)`.
6. **Zmiana ekranu bez czekania na jej przyjęcie.** `flip_commit` czekał aktywnie na 0x2120
   bit 2 (przyjęcie nowego początku obrazu), w wątku list o najwyższym priorytecie: średnio
   ok. 0,4 ms na klatkę zabrane grze (przerwa po SwapBuffers 5,97 → 6,50 ms). Teraz sam zapis
   0x216C; na przyjęcie czeka `list_idle` przed pierwszą listą następnej klatki
   (`tgl_flip_wait`), zwykle już po fakcie. Przerwa wróciła do 5,93 ms.

| Pomiar (pełny ekran, domyślne ustawienia) | ICD z a7b9906 | 58b4099 (p. 1–5) | p. 1–6 |
| --- | ---: | ---: | ---: |
| Quake 3 `demo001` 640×480 | 60,2 fps | 58,6 fps | 59,8 fps |
| Quake 3 `demo001` 1024×768 | 29,2 fps | 29,7 fps | 29,7 fps |
| Serious Sam `ssrun.sh` 80 s | mruga | 48,1 fps | 48,7 fps, bez mrugania |

Reszta różnicy w Quake 3 640×480 (ok. 0,7%) to poprawna kolejność: ekran zmienia się dopiero po
całej klatce w układzie. `flipwait` w wątku gry 463 µs na klatkę (czekanie na przyjęcie zmiany
przed następną listą). Logi: `work/results/ss/` (`dg3`–`dg5`, `fx1`–`fx3`), `work/results/q3/hd-*`,
`fx2-*`, `nw-*`, `work/results/ss/nw1`. Serious Sam: reklama `DEMO32.EXE` zostaje po wyjściu z gry i spowalnia następny przebieg
o połowę; `ssrun.sh` zamyka ją przed i po pomiarze (`PSLIST.EXE wynik DEMO32.EXE`).

### Potrójny bufor (`flipbufs=3`, domyślnie)

Bufory Flipu: B (programu), A i C, cel przechodzi po kolei przez wszystkie. Następna klatka
rysuje do bufora zdjętego z ekranu klatkę wcześniej, więc jej lista nie czeka na przyjęcie
ostatniej zmiany (`tgl_flip_wait` tylko przy dwóch buforach); zamiast tego `flip_commit`
sprawdza przyjęcie poprzedniej zmiany przed zapisem kolejnej (`flip_acc`, zwykle od razu).
Bez vsync gotowa klatka nie czeka w kolejce, a gra nadal wyprzedza układ najwyżej o klatkę
(`lazyfinish`), więc opóźnienie sterowania się nie zwiększa. Brak pamięci na trzeci bufor:
zostają dwa.

| Pełny ekran | 2 bufory | 3 bufory |
| --- | ---: | ---: |
| Quake 3 `demo001` 640×480 | 59,7 fps | 61,6 fps |
| Quake 3 `demo001` 1024×768 | 29,7 fps | 29,7 fps |
| Serious Sam `ssrun.sh` 80 s | 48,7 fps | 49,6 fps, bez mrugania |

Logi: `work/results/q3/tb2-*`, `tb3-*`, `work/results/ss/tb3`.

## Menu Serious Sama: zaległość list w klatkach dorysowywanych (22.12.2026)

Użytkownik: po wyjściu z dema klawiszem Esc menu było bardzo wolne, mysz prawie się nie
ruszała; problem istniał od dawna. Pomiar: `tools/tecra/ss/ssmenu.sh` (gra od razu w menu,
`Scripts\SSMenu.ini`: `sam_bAutoPlayDemos = 0`, 60 s, wpisy `TRIDGL.INI` na czas przebiegu
z wiersza poleceń, liczba przestojów i rozkład klatek z logu ICD).

**Objaw** (pewne): na 6072 klatki w 55 s 6026 trwało średnio 1,2 ms, a 44 od 0,1 do 1 s (razem
39 s). 24 razy ICD zapisał „lista nie została pobrana w 1000 ms” (`xfer_wait`); po limicie
lista przepadała. Przy `lazyfinish=0` albo `flip=0` przestojów brak, klatka równo ok. 15 ms.

**Przyczyna** (pewne, z kodu i liczników): menu nie czyści koloru, więc każda klatka idzie
przy `flip=1` jako dorysowywana: kopia celu na pokazywany bufor zamiast Flipu (na koniec
„Flipów 0, kopii 6073”). W tej ścieżce przy `lazyfinish=1` ICD tylko uruchamiał listę, gdy
układ akurat stał (`tgl_list_kick_idle`). Hamulca z kopii do okna (`present_list`: gdy od
poprzedniej klatki nie uruchomiono nowej listy, czekamy na układ, `lf_throttle`) tu nie było.
Menu kosztuje procesor ok. 1 ms, a układ ok. 15 ms na klatkę, więc procesor dopisywał do
rosnącej listy dziesiątki klatek („przedłużeń listy” 144 264 przy 90 uruchomieniach list), aż
do końca odcinka 3 MB. Układ miał wtedy ponad sekundę zaległej pracy: obraz i mysz z
sekundowym opóźnieniem, `xfer_wait` przekraczał limit i klatki przepadały. W grze procesor jest
wolniejszy niż układ, więc zaległość nie narasta.

**Poprawka** (`gl/surf.c`): wspólny hamulec `present_throttle` / `present_kick` dla kopii do okna
i klatek dorysowywanych przy Flipie. ICD wyprzedza układ najwyżej o klatkę.

| Pomiar (pełny ekran 640×480, domyślne ustawienia) | Przed | Po |
| --- | --- | --- |
| Menu, `ssmenu.sh` 60 s | 44 klatki 0,1–1 s, 24 przekroczenia limitu | 0 przestojów, 14,9 ms na klatkę, najdłuższa 88 ms |
| Intro i dema, `ssrun.sh` 80 s | 49,6 fps | 50,3 fps |

Logi: `work/results/ss/menu1`, `menu-lf0`, `menu-fl0`, `menu-fix`, `demo-fix`.

Quake 3 z poprawką bez zmian (`q3run.sh`, pełny ekran, `demo001`): 640×480 61,2 fps (ICD z
v0.1.7: 61,6), 1024×768 29,7 fps (29,7).

## Quake 3 za ciemny w pełnym ekranie: osierocony kontekst D3D (22.12.2026)

Użytkownik: obraz Quake 3 w pełnym ekranie ciemny we wszystkich przebiegach, a dwa dni
wcześniej (ten sam ICD, `PCIRetryOff` sprawdzony wcześniej) jasność była dobra. Z
`+set r_ignorehwgamma 1` jasność dobra.

**Jak Quake 3 ustawia jasność** (pewne, ze źródeł gry): w pełnym ekranie 16 bpp przy sprzętowej
gammie i `r_overBrightBits 1` gra rysuje oświetlenie o połowę ciemniej (`identityLight` 0,5)
i podwaja jasność rampą `SetDeviceGammaRamp` (wpis i → 2i). Napis „GAMMA: hardware w/ 0
overbright bits” w konsoli powstaje, zanim gra policzy tę wartość, więc nie mówi nic o
rzeczywistej. Zrzut ekranu gra przelicza tą samą rampą, dlatego zrzuty miały poprawną jasność.
Jeśli układ nie stosuje rampy do obrazu, ekran jest dwa razy za ciemny.

**Jak rampa dochodzi do obrazu** (pewne z kodu `.drv`, skutki zmierzone): eksport
`GAMMARAMPCONTROL` zapisuje rampę do tablicy DAC (od początku powrotu pionowego, starsze bajty
słów do 0x3C9). W trybach powyżej 8 bpp tablicę włącza SR99 bit 0. Z pomiaru: przy bicie 0 = 0
obraz omija tablicę, a odczyt DAC daje młodsze 6 bitów zapisanych wartości (i & 63), czyli
tablica pracuje jak 6-bitowa; przy bicie 0 = 1 odczyt daje pełne 8 bitów, a obraz idzie przez
tablicę. `.drv` ustawia SR99 bit 0 przy każdej zmianie trybu, ale od razu go gasi, gdy w G jest
zapalony bit 6 słowa +0x5A (albo bit 2 słowa +0x62).

**Kto zapala G+0x5A bit 6** (pewne z kodu oryginalnego HAL-a): ContextCreate, gdy działa
kolejka zapisów (G+0x5A bit 8) i listy komend (G+0x56 bit 18 = 0), a nie ma bitów 7 i 29. Ten
sam warunek sprawdza ContextDestroy i rysowanie. Gasi go (razem z bitem 28, wyjątkiem dla gier
LithTech) tylko ContextDestroy, gdy tablica kontekstów oryginału jest pusta. DestroyDDLocal
oryginału, wołany przez Windows przy sprzątaniu po procesie, zwalnia tylko tablicę uchwytów
powierzchni tego obiektu DirectDraw. Kontekstów nie niszczy i bitu nie gasi.

**Przyczyna** (pewne, zmierzone): proces z kontekstem D3D zakończony bez ContextDestroy
(Tibia zabita przy `t76run.sh stop`, przerwany W2DTEST) zostawiał G+0x5A bit 6 do restartu
Windows. Liczniki HAL-a na Tecrze: 8 × ContextCreate, 7 × ContextDestroy. Na pulpicie bez
żadnego programu D3D G+0x5A = 0x00850340. Quake 3 zmienia tryb na 640×480, `.drv` gasi SR99
bit 0, a rampa gry (wpis 64 → 128, 128 → 255) trafia do DAC, ale obrazu nie zmienia. Dwa dni
wcześniej Tibii z serwerem jeszcze nie uruchamialiśmy.

**Poprawka** (`hal/newhal.c`, `impl_destroy_ddlocal`): gdy po DestroyDDLocal nie zostaje żaden
żywy kontekst (nasz licznik spada do zera), HAL gasi G+0x5A bity 6 i 28, tak jak ContextDestroy
oryginału przy pustej tablicy. Kontekstów oryginału nie niszczymy: ContextDestroy sięgałby do
tablic powierzchni, które DirectDraw już zwolnił. Ich pamięć zostaje do restartu.

| Sprawdzenie na Tecrze (`GAMMATST c`, próbki co 250 ms) | G+0x5A | SR99 | Obraz |
| --- | --- | --- | --- |
| przed poprawką, Quake 3 po zabitej Tibii | 0x00850340, w grze 0x08850140 | 00 | ciemny |
| po poprawce, w trakcie W2DTEST | 0x08850140 | 01 | – |
| po poprawce, W2DTEST zabity przez agenta | 0x00850300 | 01 | – |
| po poprawce, Quake 3 | 0x00850300, w grze 0x08850100 | 01 (rampa 64 → 128) | jasny (użytkownik), 61,3 fps |

**Narzędzie** `GAMMATST.EXE` (`tools/tecra/bench/gammatst.c`): bez argumentów odczyt rampy GDI,
SR99, maski i tablicy DAC na pulpicie oraz próba rampy tożsamościowej. W trybie
`GAMMATST plik c limit_s program [argumenty]` uruchamia program (np. Quake 3) i co 250 ms
zapisuje każdą zmianę SR99, tablicy DAC i słów flag G (+0x56, +0x5A, +0x5E, +0x62, adres G z
bloku `TridHalIcd`). Odczyt bierze Win16Mutex, więc działa też przy pełnym ekranie innego
programu. Dwie pułapki, obie sprawdzone na Tecrze:
- Odczyt tablicy DAC w czasie rysowania obrazu dawał przy włączonej tablicy białe kropki na
  ciemnym ekranie wczytywania Quake 3 (dwa razy na dwa przebiegi). Na jasnym pulpicie ich nie
  widać. Narzędzie czyta teraz tablicę od początku powrotu pionowego (0x3DA bit 3) i kropek nie
  było.
- Kolejne odczyty 0x3C6 przełączają port na ukryty rejestr trybu DAC (jedna próbka zwróciła 0x30
  zamiast maski 0xFF). Zapis maski przez `.drv` w takiej chwili trafiłby w tryb kolorów. Tryb
  `c` maski nie czyta, a pojedynczy odczyt na pulpicie zeruje licznik odczytem 0x3C8.

Uwaga do pomiarów: `+set r_ignorehwgamma 1` w wierszu poleceń Quake 3 zostaje w `q3config.cfg`
(zmienna zapamiętywana). Ustawienie gry wróciło do 0. Logi: `work/results/q3/gam-*.txt`,
`GF-*.txt`.
