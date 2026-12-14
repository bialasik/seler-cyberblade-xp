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
Quake 3 używa mipmap, więc tekstur w AGP w ICD nie robimy. Przepustowość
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

Sam próg w układzie prawie nic nie daje: fragment odrzucony testem alfa kosztuje układ
ok. 70% fragmentu rysowanego (GLBENCH p: 8 warstw odrzuconych 9,6 ms wobec 13,1 ms
rysowanych, pewne). Zysk daje dopiero pomijanie całych trójkątów, ale i tak najwyżej
ok. 4% przy N = 32. Dym i krew kosztują głównie w pełni widoczne cząstki. Zmiany obrazu
przy N = 16 i 32 nie były jeszcze oglądane.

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

## Potoki pikseli: ile pikseli na takt (14.12.2026, `work/results/g5/glf_p.txt`)

Wcześniejsza uwaga „jeden potok pikseli” (porównanie z TNT2) była błędna. `GLBENCH p`, okno
640×480×16, koszt warstwy na całe okno = (czas klatki − `pusty`) / 8:

| Test | µs na warstwę | Mpix/s |
| --- | ---: | ---: |
| `kolor` (bez tekstury, bez Z) | 1185 | 259 |
| `z` (bez tekstury, zapis i test Z, wszystkie przechodzą) | 962 | 319 |
| `near1` / `lin1` (jedna tekstura 256×256, 1 teksel na piksel) | 2029 | 151 |
| `lin4mip` (jedna tekstura, pomniejszenie, poziom 64×64) | 1412 | 218 |
| `lm` (dwie tekstury, bez Z) | 3343 | 92 |

- Bez tekstury układ rysuje 259–319 Mpix/s. Zegar rdzenia wynosi według broszur najwyżej
  166 MHz (w Tecrze niezmierzony), więc układ robi co najmniej dwa piksele na takt: ma co
  najmniej dwa potoki (pewne przy zegarze ≤ 166 MHz). Zgadza się z publicznymi danymi
  (`docs/01`: 2 potoki, 332 Mpix/s).
- Test `z` zapisuje kolor oraz czyta i zapisuje Z, czyli ok. 6 B na piksel: 319 Mpix/s to
  ok. 1,9 GB/s. To więcej niż szyna 64-bitowa SDR przy 100–133 MHz (0,8–1,06 GB/s), więc
  szyna jest prawdopodobnie 128-bitowa albo układ ma pamięć podręczną Z (do sprawdzenia;
  zegarów nie zmieniamy ani nie mierzymy zapisem).
- Z teksturą przepustowość spada do ok. połowy (151 Mpix/s przy 256×256, 218 przy 64×64),
  z dwiema teksturami do ok. 92 Mpix/s. Granicą w Quake 3 jest więc teksturowanie
  (pobieranie tekseli i pamięć podręczna tekstur), nie liczba potoków (prawdopodobne).
- Porównanie z TNT2 (`work/outnv208/`, sterownik 2.08): TNT2 też ma dwa potoki i szynę
  128-bitową, ale teksturuje bez spadku do połowy (według publicznych danych ok. 300
  Mtex/s przy jednej teksturze). Różnica w 1024×768 to tempo teksturowania układu, a nie
  coś, co sterownik TNT2 robi inaczej: domyślnie też kopiuje obraz na ekran
  (`EnableBufferFlipping` = 0), nie czeka na odświeżenie (`EnableVBlankWait` = 0), ma bufor
  komend 256 KB z uruchomieniem od ok. 9,5 KB, tekstury także w AGP.
