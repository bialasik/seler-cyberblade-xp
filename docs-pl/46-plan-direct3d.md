# Direct3D: gdzie sterownik traci czas i plan poprawek

26.12.2026 · Tecra 8200 · 1023:9910 rew. 63h · Windows 98 SE · HAL `new` + oryginał 6.50.6046 · [wersja angielska](../docs/46-direct3d-plan.md)

**Stan:** etapy 1 (`kick`, p. 3a), 2 (`texblt`, p. 3b) i 3 (`alphazero`, p. 3c) zrobione, sprawdzone na Tecrze i domyślnie włączone. Etap 4 (`texopaque`, p. 3d) zrobiony i sprawdzony, ale domyślnie wyłączony, bo minimalnie zmienia obraz. Etap 5 (`maxq` przy `Blt`, p. 3e) zrobiony i domyślnie włączony. Etap 6 zmierzony (p. 3f i 3i): własna pętla trójkątów odpada, bo oryginał jest już przy granicy zapisu do AGP. Zacięcia przy dogrywaniu tekstur w GTA III usunięte (p. 3g). `maxq` liczy klatki zamiast list (p. 3h). Wczytywanie palet z wyprzedzeniem sprawdzone i odrzucone (p. 3j). Dalszy plan, z analizy 3DMark 2000 Helicopter High: [48](48-plan-helicopter.md).

**Wniosek.** Gry dzielą się na trzy grupy i każdą hamuje co innego. Najwięcej jest do odzyskania tam, gdzie procesor i układ czekają na siebie nawzajem: oryginał
uruchamia układ dopiero po zbudowaniu całej klatki. W Carmageddonie 2 kosztuje to ok. 9 z 32 ms. W grach ograniczanych przez wypełnianie (Need for Speed III,
3DMark 2000) bez zmiany obrazu zostało 3–9%. Reguły są ogólne, żadna nie rozpoznaje gry.

## 1. Co ogranicza poszczególne gry

| Program | Klatka | Co ogranicza | Czas w sterowniku na klatkę |
| --- | --- | --- | --- |
| Need for Speed III, 1024×768×16, DirectX 5 | 34,2 ms start, 32,0 jazda | układ, zajęty w 99,5% | Flip 20,6–23,7 ms, `DrawPrimitives2` 1,8–2,9 |
| 3DMark 2000 Helicopter, trzy poziomy, DirectX 7 | 33 / 46 / 105 ms | układ, 99–100% | Flip 21 / 27 / 62, `DrawPrimitives2` 2,0 / 3,3 / 9,6 |
| 3DMark 2000 Adventure, trzy poziomy | 35 / 39 / 43 ms | układ; w High procesor jest tuż za nim | Flip 25 / 18 / 9, `DrawPrimitives2` 1,4 / 3,1 / 5,6 |
| GTA III, 640×480×16, DirectX 8 | intro 34 ms (limit 30 fps), w cięższych scenach 39–57; gra 50 na ulicy, 48 w mieście (p. 3h) | zależy od sceny: procesor i układ są blisko siebie | `DrawPrimitives2` 6,5–7,1, w cięższych scenach 12,7 |
| Carmageddon 2 Demo, 640×480×16, DirectX 5 | 31,6 ms | **czekanie**: układ pracuje tylko przez 28% czasu | jedno `Blt` 9,6, pięć `Lock` 1,4, `DrawPrimitives2` 1,5 |
| Half-Life: Uplink, 640×480×16, DirectX 6 | mediana 14,0 ms (limit gry 72 fps) | limit gry | zwykle ok. 1; dziewięć małych `Blt` w 6 s trwało po 2–38 ms |

NFS3 z ustawieniami domyślnymi, pozostałe z `z16=1` i `maxq=1`. 3DMark mierzony samymi testami gier (`m2kgames.py`).

## 2. Punkty w sterowniku

| # | Co robi sterownik | Gdzie | Skutek | Pewność |
| --- | --- | --- | --- | --- |
| 1 | Lista rusza dopiero po zamknięciu, a zamyka ją Flip, `Blt`, `Lock` albo zapełnienie 3 MB. `DrawPrimitives2` umie uruchomić gotową listę przy wolnym układzie, ale w trakcie klatki żadna nie jest gotowa | 0xB00BE8D0 (zamknięcie), 0xB00BE9A4 (start), 0xB00F2140 | Układ stoi, gdy procesor buduje klatkę. Pierwsza synchronizacja czeka potem na całą jego pracę | pewne |
| 2 | `Blt` z pamięci systemowej (wgranie tekstury) opróżnia całą kolejkę, nie sprawdzając, czy układ używa celu | 0xB00BBD90 | Szarpnięcia przy dogrywaniu tekstur w grach DirectX 5–7. `texup` obejmuje tylko `TEXBLT` | pewne co do kodu; że małe `Blt` w Half-Life to tekstury, prawdopodobne |
| 3 | `Lock` przy D3D opróżnia całą kolejkę bez względu na powierzchnię | 0xB00B405E | Gry piszące wskaźniki po tylnym buforze czekają na układ w każdej klatce | pewne |
| 4 | Przy mieszaniu układ czyta i zapisuje cel także tam, gdzie alfa wynosi 0 | stan z gry | 3–4% czasu układu w Helicopterze | pewne, pomiar |
| 5 | Mieszanie zostaje włączone dla nieprzezroczystych tekstur | stan z gry | 5–9% czasu układu w NFS3, 0 w 3DMarku | pewne, [44](44-plan-nfs3-d3d.md) p. 4b |
| 6 | `DrawPrimitives2` sprawdza od nowa cały stan przy każdym wywołaniu i woła funkcję przez wskaźnik dla każdego trójkąta | 0xB00F2140, 0xB00E2AA0 | Ok. 6–10 µs na wywołanie i 0,15–0,45 µs na trójkąt, razem z naszymi opcjami | liczby orientacyjne (dopasowanie do zdarzeń) |
| 7 | `maxq` skraca kolejkę tylko po `Flip` | `trim_queue` w `hal/newhal.c` | Gry wyświetlające przez `Blt` (Half-Life) trzymają 3 listy w kolejce, a sama kopia czeka na następną klatkę: obraz spóźnia się o 2–5 klatek. Naprawione w etapie 5 (p. 3e) | pewne |
| 8 | W oknie Clear i EndScene czekają na układ | [03](03-analiza-sterownika-win98.md) punkt 8 | Procesor i układ nie pracują równolegle; opcja `e1` to usuwa, ale nie jest dokończona | pewne |

## 3. Plan

| Etap | Zmiana | Komu pomaga | Spodziewany zysk | Obraz |
| --- | --- | --- | --- | --- |
| 1 | Układ rusza w trakcie klatki (`kick`) | gry z `Lock` albo `Blt` co klatkę, gry ograniczane przez procesor | zmierzone: Carmageddon 2 35,0 → 25,7 ms (p. 3a) | bez zmian |
| 2 | `texup` także dla `Blt` | gry DirectX 5–7 dogrywające tekstury | zmierzone: Half-Life 17,6 → 15,1 ms, z latarką 22,6 → 17,0 ms (p. 3b) | bez zmian |
| 3 | Test alfa > 0 przy mieszaniu (`alphazero`) | gry z dymem, drzewami, cząstkami | zmierzone: Helicopter −1,0 / −1,6 / −2,8 ms (ok. 3%, p. 3c) | bez zmian ponad szum układu |
| 4 | Bez mieszania dla nieprzezroczystych tekstur (`texopaque`, krok 3b z [44](44-plan-nfs3-d3d.md)) | NFS3 i podobne | zmierzone: NFS3 w 16 bpp −1,3 do −2,4 ms (5–9%), w 32 bpp −4,8 ms (10%, p. 3d) | różnica o jeden stopień koloru |
| 5 | `maxq` także przy wyświetlaniu przez `Blt` | Half-Life i podobne | zmierzone w `BLTLAG`: 126 → 51 ms, gdy hamuje układ, 51 → 27–34 ms, gdy procesor; fps bez zmian (p. 3e) | bez zmian |
| 6 | Tańszy `DrawPrimitives2`: najpierw pomiar, potem decyzja | GTA III, Half-Life | własna pętla trójkątów odpada (p. 3i); wczytywanie palet z wyprzedzeniem też, bo daje ok. 0,4% (p. 3j) | bez zmian |

Etapy 1 i 2 można wgrać razem, bo oba wymagają restartu Windows. 3DMark zyska głównie na etapie 3, czyli ok. 3–4% w Helicopterze i prawie nic w Adventure.

Punkt 3 nie ma własnego etapu: po etapie 1 `Lock` ma na co czekać dużo krócej, a pominięcie czekania byłoby niebezpieczne. Punkt 8 (okno) też zostaje na później,
bo żadna z mierzonych gier nie rysuje w oknie, a `e1` wymaga jeszcze prób z przełączaniem na DOS ([06](06-tryb-new.md)).

### Etap 1: układ rusza w trakcie klatki

- Po każdym `DrawPrimitives2`: gdy w pierścieniu nie ma zamkniętych list, w bieżącej jest co najmniej N bajtów, a układ jest wolny, zamknąć ją i uruchomić
  funkcjami oryginału. Oryginał sam tak robi, gdy bufor się zapełni, więc stan układu przechodzi między listami (pewne z kodu).
- **Nie uruchamiać, dopóki czeka zmiana obrazu** (0x2120 bit 2 = 0): start oryginału potrafi wtedy czekać do odświeżenia ekranu.
- **Najpierw rozliczyć `texup`,** potem zamykać listę, bo jego dziennik przypisuje tekstury do numeru listy.
- **Koszt:** w grze ograniczanej przez układ kolejka nie jest pusta, więc całość kończy się na porównaniu dwóch słów w RAM-ie. Rejestry czytać dopiero po
  przekroczeniu progu. Jedno uruchomienie to ok. 7 µs w układzie i 10 µs procesora. Próg dobrać pomiarem z 1, 4 i 16 KB.
- **Model** (zapis zdarzeń, praca układu rozłożona według długości poleceń): czekanie spada z ok. 11 do ok. 2 ms na klatkę, a próg prawie nie ma znaczenia.
  Sam etap 2 bez etapu 1 nic w Carmageddonie 2 nie da, bo czekanie przeniesie się z `Blt` na `Lock`.

### Etap 2: `texup` dla `Blt`

- Kopiować samemu tylko zwykłe wgranie: źródło w pamięci systemowej, cel to tekstura w karcie, ten sam format i rozmiar, bez klucza koloru. Reszta idzie przez oryginał.
- Reguły bezpieczeństwa są gotowe w `hal/texup.c`: czy cel jest w użyciu, w której liście i czy uruchomiona lista ma operację 2D za trójkątem.
- Dziś każde `Blt` unieważnia dziennik `texup`, więc etap poprawi też gry mieszające `Blt` i `TEXBLT`.
- `Lock` tekstury zostaje na później: program pisze wtedy do karty, kiedy chce, a to przy pracującym układzie grozi zawieszeniem ([07](07-opengl.md), przyczyna B).

### Etap 3: test alfa > 0

- Warunki: mieszanie `SRCALPHA` z `INVSRCALPHA` albo `ONE`, test alfa wyłączony przez grę, zapis Z i szablon wyłączone. Piksel z alfą 0 nic wtedy nie zmienia,
  niezależnie od tekstury, więc nie trzeba wiedzieć, co w niej jest.
- Wstawki w strumieniu poleceń i samoczynne usypianie są już w `hal/dp2.c` (opcja `opaque`). Trzeba dodać stany i osobny licznik opłacalności.

| Klatka 3DMarka | Dziś | Z testem alfa | Inne piksele wobec wzorca (powtórka bez zmian) |
| --- | --- | --- | --- |
| Helicopter Low | 30,46 ms | 29,57 ms | 80 (111) |
| Helicopter Medium | 49,02 ms | 46,98 ms | 206 (232) |
| Helicopter High | 125,69 ms | 120,13 ms | 498 (400) |
| Adventure Low | 40,95 ms | 40,77 ms | 61 (85) |
| Adventure Medium | 45,27 ms | 45,11 ms | 310 (245) |

W Helicopter High liczba dotyczy porównania z powtórką. NFS3 sama włącza test alfa, więc nic tu nie zyska.

### Etap 6: najpierw pomiar

Część kosztu `DrawPrimitives2` to sam zapis listy do pamięci AGP (588 MB/s), którego własny kod nie usunie. W Helicopter High to ok. 4 z 9,6 ms. Przed pisaniem czegokolwiek
odtworzyć na Tecrze te same wywołania z GTA III przez oryginał i przez próbną pętlę. Jeśli pętla nie będzie szybsza o co najmniej 30%, etap odpada.

## 3a. Wyniki etapu 1 (26.12.2026)

Opcja `kick` w sekcji `[new]` pliku `HAL.INI`, domyślnie włączona; `kick=0` przywraca zachowanie oryginału. Kod: `hal/kick.c`, test na Macu: `hal/tests/kicktest.c`.

| Program | Bez opcji | Z opcją |
| --- | --- | --- |
| Carmageddon 2, `z16=1 maxq=1`, po 226 wywołań `DrawPrimitives2` na klatkę | 35,0 ms | **25,7 ms** |
| Carmageddon 2, ustawienia domyślne (sceny różne: 252 i 194 wywołania) | 44,2 ms | 26,7 ms |
| `D3DBENCH`, pełny ekran: testy z `Lock` (`bblock`, `texfree`, `upload`, `texlock`) | 5,5 / 8,8 / 14,4 / 8,8 ms | 4,5 / 7,5 / 13,2 / 8,3 ms |
| `D3DBENCH`, w oknie | | o 2–10% krócej w 15 z 20 testów, żaden nie wolniejszy |
| GTA III, intro | 34,8 ms | 34,7 ms |
| Need for Speed III, start wyścigu | 27,6 ms | 27,6 ms |
| 3DMark 2000, sześć testów gier | | różnice do 0,3% |
| Half-Life: Uplink | 17,64 ms | 17,65 ms |

Przeciwnicy w Carmageddonie 2 są losowi, więc sceny się różnią i porównywać trzeba przebiegi z podobną liczbą wywołań. `Blt` z teksturą czeka tam 0,5 zamiast 9,7 ms na klatkę.

- **Bramka, której nie było w planie.** Pierwsza wersja ruszała w każdej grze i w GTA III wydłużała `Flip` z 3,3 do 6,2 ms: `maxq=1` każe mu czekać na zaczętą listę, a gra nie
  miała na czym zyskać, bo w trakcie klatki nie czeka na układ. Opcja śpi więc, dopóki w co najmniej 4 z 8 klatek `Lock`, `Blt` albo koniec sceny w oknie nie czeka
  na układ przez co najmniej 0,3 ms. Zasypia, gdy takich synchronizacji jest mniej.
- **Uruchamianie list:** gdy lista ma co najmniej 256 B, najwyżej co 0,5 ms (`kickb`, `kickus`). Przy odstępie 0,3 / 1 / 3 ms czekanie w `Blt` to 0,5 / 0,85 / 1,3 ms na klatkę,
  a jeden start kosztuje procesor 10–11 µs.
- **Nie rusza,** gdy program trzyma zablokowaną powierzchnię, zmiana obrazu czeka, ekran ma DOS, trwa nagrywanie bloku stanów albo antyaliasing całej sceny (oryginał
  trzyma wtedy listę do końca sceny).
- **Po Flipie i `Blt`** gotowa lista rusza od razu, gdy układ jest wolny, także przy śpiącej bramce.
- **Obraz:** 20 testów `D3DBENCH` na pełnym ekranie i w oknie identyczne co do bajtu; `W2DTEST` 0 złych pikseli.
- **Stabilność:** 60 s intra GTA III pod `D3DHANG.EXE` 0 postojów (jeszcze bez bramki, czyli ze startami w każdej klatce); `GDISTRES` z `D3DBENCH` w oknie przez 89 s,
  0 złych pikseli; w Carmageddonie 2 jazda, przejście na pulpit i powrót.
- **Przejście na pełnoekranowy DOS:** sprawdzone później dla wszystkich etapów (p. 3k).
- **Half-Life** ma małe `Blt` tylko w ok. 40% klatek, więc bramka śpi. Te czekania (średnio 2,9 ms na klatkę) usunął etap 2 (p. 3b).

## 3b. Wyniki etapu 2 (26.12.2026)

Opcja `texblt` w sekcji `[new]` pliku `HAL.INI`, domyślnie włączona; `texblt=0` przywraca zachowanie oryginału. Działa tylko razem z `texup`. Kod: `hal/texblt.c`,
test na Macu: `hal/tests/texuptest.c`.

| Program | Bez opcji | Z opcją |
| --- | --- | --- |
| Half-Life: Uplink, początek gry | 17,6 ms (56,7 fps) | **15,1 ms (66,3 fps)** |
| w tym klatki z wgrywaniem tekstur, średnio | 42,6 ms | **24,3 ms** |
| Half-Life z latarką (wgrywanie prawie co klatkę) | 22,6 ms (44,2 fps) | **17,0 ms (58,7 fps)** |
| `BLTTEX t`, trzy tekstury 128×128 w środku klatki (bez wgrywania: 38,77 ms) | 43,56 ms | 39,55 ms |
| Carmageddon 2, `Blt` na klatkę | 0,31 ms | 0,32 ms |
| GTA III, Need for Speed III | 34,8 / 27,6 ms | bez zmian |
| 3DMark 2000, sześć testów gier | | różnice do 0,3% |

- **Samo „nie czekaj na wolną teksturę” nie wystarczało:** w Half-Life poprzednia klatka zawsze jeszcze używa tekstury światła. Gdy tekstura jest wolna, kopiujemy ją na miejsce.
  Gdy jest w użyciu, a gra wgrywa ją całą, nowa treść trafia gdzie indziej: do 256 KB pamięci karty, której przy Direct3D nikt nie używa (kolejka `.drv`), albo z powrotem do
  jej własnej pamięci. Sterownik przestawia adres w opisie tekstury. Listy już zapisane czytają starą treść, następne nową.
- **Powrót na miejsce:** przed `Lock`, zwykłym `Blt`, kluczem koloru i zniszczeniem powierzchni tekstura wraca do swojej pamięci z kopii w RAM-ie.
- **Lista przycinania:** Half-Life daje do każdego `Blt` listę z jednym prostokątem równym celowi (`IsClipped=1`, `dwRectCnt=1`). Pierwsza wersja odrzucała każde takie `Blt` i w tej grze nic nie dawała.
- **Kopiowanie do karty zwalnia, gdy układ rysuje:** 32 KB trwa w Half-Life 0,24–3,3 ms. To jest reszta kosztu, 0,4 ms na klatkę bez latarki.
- **Obraz:** 20 testów `D3DBENCH` na pełnym ekranie i w oknie identyczne co do bajtu, `W2DTEST` 0 złych pikseli. `BLTTEX` (losowa gra ze sprawdzaniem kolorów): 6 przebiegów, ok. 100 tys. wgrań,
  477 sprawdzonych klatek, 0 błędów.
- **Stabilność:** pod `D3DHANG.EXE` 50 s chodzenia z latarką w Half-Life i 55 s intra GTA III, 0 postojów; `BLTTEX` w oknie przy `GDISTRES` przez 65 s, 0 złych pikseli;
  w Carmageddonie 2 jazda, przejście na pulpit i powrót.
- **Przejście na pełnoekranowy DOS:** sprawdzone później dla wszystkich etapów (p. 3k).
- **Przerywane linie na ścianach Half-Life nie są skutkiem opcji (pewne).** Z bliska widać czasem pionowe, jasne, przerywane linie szerokości jednego piksela, w równych odstępach. Ten sam widok, wczytany
  z zapisu gry, ma je w tych samych miejscach także przy `kick`, `texblt`, `opaque`, `texup`, `z16`, `guard` i `maxq` równych 0. Prawdopodobna przyczyna: gra rysuje ścianę dwa razy (tekstura, potem światło), a tam,
  gdzie Z przeskakuje o stopień, drugi przebieg przegrywa test Z.

## 3c. Wyniki etapu 3 (26.12.2026)

Opcja `alphazero` w sekcji `[new]` pliku `HAL.INI`, domyślnie włączona; `alphazero=0` ją wyłącza. Kod: `hal/dp2.c` (`dp2_blend`), test na Macu: `hal/tests/dp2test.c`.

| Program | Bez opcji | Z opcją |
| --- | --- | --- |
| 3DMark 2000 Helicopter, trzy poziomy | 33,04 / 45,73 / 105,09 ms | **32,02 / 44,13 / 102,30 ms** (−3,1 / −3,5 / −2,7%) |
| 3DMark 2000 Adventure, trzy poziomy | 35,45 / 38,73 / 43,44 ms | 35,41 / 38,72 / 43,44 ms |
| `ALPHA0 t`, warstwy z całkiem przezroczystą teksturą | 25,9 ms | 19,7 ms |
| `ALPHA0 t`, tekstura przezroczysta w połowie | 25,9 ms | 23,8 ms |
| GTA III, Carmageddon 2 | | bez zmian, opcja śpi przez 92–93% wywołań |
| Need for Speed III, Half-Life | 27,6 / 15,1 ms | bez zmian: NFS3 sama włącza test alfa, w Half-Life opcja nie znalazła nic do zmiany |

Cały zestaw domyślny 3DMarka 2000 z etapami 1–3 przy `maxq=1`: **1685 punktów** (przed etapem 1: 1662). Wersja v0.2.4 z ustawieniami domyślnymi (`maxq=2`) i `z16=1`: **1692 punkty** (26.12.2026, v0.2.3: 1668), v0.2.5: 1693, v0.2.6: 1689.

- **Warunki:** mieszanie `SRCALPHA` z `INVSRCALPHA` albo `ONE`, tekstura, brak testu alfa z gry, zapis Z, szablon i wygładzanie krawędzi wyłączone. Przed trójkątami wchodzą trzy stany (próg 0, funkcja
  `GREATER`, włączenie), po nich wracają wartości z gry.
- **Układ zapisuje Z także przy `ZENABLE=0`,** jeśli zapis Z jest włączony (pewne, `ALPHA0`; [08](08-rejestry-3d.md)). Warunkiem jest więc wyłączony zapis Z, a nie wyłączony test Z.
- **Usypianie, wspólne z `opaque`:** opcje śpią, gdy poprawiane trójkąty pokrywają za mało pikseli, a od teraz także wtedy, gdy w ponad połowie klatek układ kończy przed procesorem. Wtedy
  mniej pracy układu nic nie daje, a sprawdzanie kosztuje procesor. `[new] gate=0` wyłącza usypianie, tylko do prób.
- **Koszt procesora:** pierwsza wersja liczyła pole każdego trójkąta i kosztowała w Helicopter High 2,7 ms na klatkę. Teraz szacuje je z najwyżej ośmiu trójkątów na polecenie: przy 220 trójkątach
  41,0 → 2,8 tys. taktów. `memcpy` HAL-a kopiuje po 4 bajty zamiast po jednym;
  w NFS3 nie widać różnicy (`DrawPrimitives2` 2,11 → 2,10 ms na klatkę). Czasy klatek 3DMarka w tabeli są z pierwszej wersji.
- **Obraz:** `ALPHA0` rysuje te same losowe klatki z opcją i bez niej: w 140 klatkach 25 innych pikseli, a między dwoma rysowaniami bez opcji 31, czyli szum układu. Różnice w buforze Z też
  są na poziomie szumu. 20 testów `D3DBENCH` na pełnym ekranie i w oknie identycznych co do bajtu, `W2DTEST` 0 złych pikseli w 45 klatkach.
- **Testy na Macu:** 200 tys. losowych strumieni poleceń bez błędu, wykryte wszystkie 13 celowo wprowadzonych błędów.
- **Stabilność:** pod `D3DHANG.EXE`, z opcją zawsze czynną (`gate=0`), 55 s intra GTA III i 30 s chodzenia z latarką w Half-Life, 0 postojów.
- **Przejście na pełnoekranowy DOS:** sprawdzone później dla wszystkich etapów (p. 3k).

## 3d. Wyniki etapu 4 (26.12.2026)

Opcja `texopaque` w sekcji `[new]` pliku `HAL.INI`, domyślnie wyłączona, bo minimalnie zmienia obraz; `texopaque=1` ją włącza. Kod: `hal/texalpha.c` (które tekstury
są nieprzezroczyste), `hal/dp2.c` (`DP2_TEX`), testy na Macu: `hal/tests/dp2test.c` i `texuptest.c`.

| Program | Bez opcji | Z opcją |
| --- | --- | --- |
| Need for Speed III 1024×768×16, start (po 3 przebiegi) | 28,1 ms (27,6–28,7) | **25,7 ms** (25,5–26,1; −9%) |
| to samo, jazda | 27,2 ms | **25,9 ms** (−5%) |
| Need for Speed III 1024×768×32, start / jazda | 47,4 / 46,6 ms | **42,6 / 41,8 ms** (−10%) |
| `ALPHA0 ot`, warstwy z nieprzezroczystą teksturą 1555 / 8888 | 23,5 / 24,2 ms | 16,4 / 16,7 ms |
| `ALPHA0 ot`, tekstura 4444 z przezroczystymi tekselami | 25,8 ms | 25,8 ms |
| 3DMark 2000, sześć testów gier | 32,0 / 44,1 / 102,3 / 35,4 / 38,7 / 43,4 ms | 32,0 / 44,1 / 102,0 / 35,4 / 38,7 / 43,5 ms: ani jednej takiej tekstury |
| GTA III, Half-Life, Carmageddon 2 | 34,8 / 15,1 / 23,5–25,7 ms | 34,7 / 15,2 / 24,8 ms, opcja śpi przez 93–95% klatek |

- **Skąd wiadomo, że tekstura jest nieprzezroczysta:** HAL czyta alfę w pamięci systemowej, gdy gra wgrywa teksturę przez `Blt` albo `TEXBLT`, i zapamiętuje wynik pod adresem każdego
  poziomu. `Lock`, wypełnienie, kopia w pamięci karty i zniszczenie powierzchni kasują wynik, a wtedy mieszanie zostaje. Tekstury wpisywane przez grę wprost do pamięci karty
  (`Lock`) nic więc nie zyskują. Formaty bez alfy są nieprzezroczyste z definicji.
- **Warunki rysowania:** `SRCALPHA` z `INVSRCALPHA`, alfa wszystkich wierzchołków 255, alfa piksela z tekstury, wierzchołków albo ich iloczynu, bez drugiej tekstury, klucza koloru i ramki (`BORDER`).
- **Koszt procesora** (zmierzony na Tecrze): 0,1 µs na wywołanie z inną teksturą, 1–4 µs na wywołanie do 34 trójkątów z nieprzezroczystą, 10 µs przy 220. Sprawdzenie 128 KB tekstury trwa
  0,3–0,4 ms, najwyżej ok. 1% procesora w trakcie gry; tekstury wgrywane w kółko, z których nikt tak nie rysuje, HAL przestaje sprawdzać.
- **Obraz:** `ALPHA0 o` podmienia tekstury w trakcie klatki na dziewięć sposobów. W 240 losowych klatkach 0,9% pikseli zmieniło się o jeden stopień koloru, a bardziej 215 pikseli wobec 316 między dwoma
  rysowaniami bez opcji. Powód różnicy: filtr układu zaniża alfę 255 do 253 ([08](08-rejestry-3d.md)), więc z mieszaniem przez „pełną” teksturę przebija odrobina tła. W NFS3 dwa
  wyścigi z opcją i bez niej różnią się na krawędziach tak samo jak dwa bez opcji, a w chmurach o 1–2 stopnie.
- **Po wyłączeniu opcji:** 40 obrazów `D3DBENCH` (pełny ekran i okno) identycznych co do bajtu z poprzednim sterownikiem, `BLTTEX` 0 złych pól ze 169 tys. narysowanych.
- **Testy na Macu:** 200 tys. losowych strumieni poleceń bez błędu, wykryte wszystkie 22 celowo wprowadzone błędy.
- **Stabilność:** pod `D3DHANG.EXE`, z opcją zawsze czynną (`gate=0`), 55 s intra GTA III i 30 s chodzenia z latarką w Half-Life, 0 postojów.
- **Zauważone przy okazji, do sprawdzenia:** jedna klatka `ALPHA0 o` (ziarno 2, klatka 24) ma dwie wersje różne o 245 pikseli, zależnie od rozmieszczenia tekstur w pamięci karty. Tak samo jest po
  wyłączeniu wszystkich opcji Direct3D z tego dokumentu, więc przyczyna leży w układzie, oryginale albo samym teście.
- **Przejście na pełnoekranowy DOS:** sprawdzone później dla wszystkich etapów (p. 3k).

## 3e. Wyniki etapu 5 (26.12.2026)

Opcja `maxq` (domyślnie 2) działa teraz także w grach, które na pełnym ekranie pokazują klatki przez `Blt`. Wymaga `kick=1`. Kod: `kick_present` w `hal/kick.c` i `blt_presents` w `hal/newhal.c`,
test na Macu: `hal/tests/kicktest.c`.

**Przyczyna opóźnienia** jest inna, niż zakładał plan (pewne, pomiar). Oryginał zamyka listę klatki przed kopią na ekran, więc sama kopia trafia na początek listy następnej klatki. Obraz
czeka, aż gra zbuduje następną klatkę, nawet gdy układ dawno skończył, a w kolejce mieszczą się jeszcze trzy klatki.

`BLTLAG.EXE`, 640×480×16, czas od początku klatki do jej pojawienia się na ekranie:

| Praca układu / procesora na klatkę | `maxq=0` | `maxq=1` | `maxq=2` | Czas klatki (0 / 1 / 2) |
| --- | --- | --- | --- | --- |
| 25 / 3 ms | 126 ms (5 klatek) | **51 ms** (2) | 76 ms (3) | 25,2 / 25,2 / 25,2 ms |
| 12 / 3 ms | 60 ms (5) | **24 ms** (2) | 36 ms (3) | 12,0 / 12,0 / 12,0 ms |
| 2 / 25 ms | 51 ms (2) | **27 ms** (1) | 27 ms (1) | 25,2 / 25,2 / 25,2 ms |
| 12 / 25 ms | 51 ms (2) | **34 ms** (1,3) | 34 ms (1,3) | 25,2 / 25,3 / 25,2 ms |
| 12 / 12 ms, procesor losowo 0–24 ms | 34 ms | **24 ms** | 26 ms | 14,6 / 15,5 / 14,8 ms |
| 25 / 25 ms, procesor losowo 0–50 ms | 98 ms | **49 ms** | 61 ms | 27,8 / 29,1 / 28,0 ms |

- **Koszt:** przy równych klatkach żaden. Przy bardzo nierównych i obciążeniu po równo `maxq=1` wydłuża klatkę o 5–6%, `maxq=2` o 1–2%, tak jak przy Flipie ([44](44-plan-nfs3-d3d.md) p. 3a).
- **Half-Life** (jedyna z mierzonych gier, która pokazuje klatki przez `Blt`): 15,0 ms na klatkę przy `maxq=0` i 15,0–15,1 przy `maxq=1`. Kopia rusza średnio 7,6 ms po `Blt`, wcześniej dopiero z następną klatką,
  czyli co najmniej 15 ms po nim. Opóźnienia na ekranie w samej grze nie mierzono.
- **Jak to działa:** kopia zostaje na początku otwartej listy, a listę uruchamia `kick`, gdy tylko układ jest wolny, także gdy jego bramka śpi. Przy `Blt` starsze listy ruszają, aż zostanie ich
  `maxq` − 1; reszta klatki, której początek układ już dostał, liczy się razem z nim. Za koniec klatki uchodzi kopia z pamięci karty na co najmniej pół ekranu.
- **Pierwsza wersja była gorsza:** zamykała osobną listę z samą kopią. Oryginał rusza gotową listę po transferze poprzedniej, a potem czeka procesorem, aż układ dorysuje resztę, więc klatki ograniczane przez
  procesor trwały o 0,5–1,6 ms dłużej.
- **Clipper:** gdy gra pokazuje klatki przez Clipper, DirectDraw przed każdą kopią czeka, aż układ skończy to, co już dostał. Wcześniejszy start wydłużał to czekanie (25,5 → 37 ms przy pracy
  po równo), więc takie `Blt` HAL zostawia jak w oryginale: opóźnienie 2 klatki, czas klatki bez zmian.
- **Gry z Flipem bez zmian:** Need for Speed III (start) sekunda po sekundzie jak przed etapem, 26,3 → 24,4 ms. Start wyścigu ma dwa warianty różne o ok. 1 ms (rywale są losowi), więc pojedyncze przebiegi trzeba powtarzać.
- **Obraz:** 40 obrazów `D3DBENCH` identycznych co do bajtu, `BLTTEX` 0 złych pól ze 173 tys. narysowanych, `ALPHA0` na poziomie szumu układu.
- **Testy na Macu:** 2000 losowych gier pokazujących klatki przez `Blt` bez błędu, wykryte wszystkie 12 celowo wprowadzonych błędów. Przypadku z Clipperem symulacja nie zna, sprawdza go `BLTLAG c`.
- **Stabilność:** pod `D3DHANG.EXE` 30 s chodzenia z latarką w Half-Life (wersja sprzed poprawki na Clipper, której gra nie używa) i 40 s intra GTA III, 0 postojów.
- **3DMark 2000** (pokazuje klatki przez Flip) sprawdzony później, bez zmian (p. 3g), tak samo przejście na pełnoekranowy DOS (p. 3k).

## 3f. Pomiar do etapu 6 (26.12.2026)

GTA III 640×480×16, `gtarun.py`, ustawienia z Tecry (`maxq=1`, wszystkie opcje włączone). Oba odcinki to intro: pierwsze 42 s i następne 20 s (konwój na moście).

**Sprostowanie (26.12.2026):** drugi odcinek był tu wcześniej opisany jako „rozgrywka, postać stoi”. To był wniosek bez sprawdzenia ekranu, i błędny: zrzuty z 51. i 75. sekundy pokazują jeszcze film. Prawdziwa gra jest zmierzona w p. 3h.

| | Intro, 0–42 s | Intro, most |
| --- | --- | --- |
| Klatka średnio | 36,4 ms (limit gry 30 fps) | **57,2 ms** (17,5 fps) |
| Klatki, w których `Flip` nie czeka na układ | 77% | **22%** |
| `DrawPrimitives2` w tych klatkach | 4,1 z 35,0 ms (12%) | 11,7 z 59,5 ms (20%) |
| `DrawPrimitives2` na klatkę: wywołania, polecenia | 22, 56 KB | 240, 108 KB |

- **Na moście `Flip` zwykle czeka na układ** (pewne). Nie znaczy to, że hamuje sam układ: przy `maxq=1` część tego czekania powodował nasz licznik kolejki (p. 3h).
- **Zacięcia po ok. 50 ms (pewne):** w 15 z 356 klatek `texup` oddaje kopię tekstury oryginałowi, a on zatrzymuje cały układ. Te klatki trwają średnio 114 ms, a 13 z nich przypada na 3 sekundy.
  Pierwsze wyjaśnienie, że gra podmienia tekstury w użyciu, było błędne: to nowe tekstury, a winny był nasz `texup` (p. 3g).
- **Koszt rysowania:** ok. 60 ns na bajt poleceń w GTA III, czyli ok. 0,4 µs na trójkąt listy indeksowanej, a stały koszt wywołania jest bliski zera (dopasowanie do zdarzeń). W Half-Life 6 µs na wywołanie i 40 ns na bajt.
- **Nasze opcje:** 3 µs na wywołanie, ok. 0,7 ms na klatkę w scenie na moście (porównanie z wyłączonymi wszystkimi poza `guard`).
- **Ile da własna pętla trójkątów:** gdyby skróciła `DrawPrimitives2` o połowę, klatka ograniczana przez procesor byłaby krótsza o ok. 6 ms (10%), ale takich klatek jest 22%, więc średnio wychodzi ok. 2% (szacunek).
  Pętli próbnej nie mierzono. Wymagałaby zastąpienia największej funkcji oryginału.

**Wniosek:** własna pętla odłożona. Najpierw zacięcia przy dogrywaniu tekstur (p. 3g), potem nagranie klatki z gry i sprawdzenie, na co idzie czas układu (p. 3h).

## 3g. Zacięcia przy dogrywaniu tekstur w GTA III (26.12.2026)

**Przyczyna (pewna): łańcuch w `texup`.** Kopia oddana oryginałowi zmienia listę w środku strumienia. `tu_done` nie wiedział wtedy, co jest w której liście, i uznawał, że nowa używa całej pamięci karty. Kopia w następnej
klatce też wypadała więc „w użyciu”, szła do oryginału, znów zmieniała listę i tak dalej, dopóki gra w każdej klatce coś wgrywała. Wystarczyło jedno zdarzenie na początku.

**Poprawka (`split` w `hal/texup.c`):** po takiej zmianie nowa lista może używać tylko tego, co poprzednia miała od swojego początku: tekstur ustawionych wcześniej i tych ze strumienia. Zapisy starej listy przechodzą więc na nową.
Gdy w tym strumieniu śledzenie się urwało, zostaje stara, ostrożna zasada. Druga poprawka: `texup` pamięta 64 zmiany palety w strumieniu zamiast 8. GTA III wysyła paletę z każdą teksturą, więc po dziewiątej reszta szła do oryginału.

GTA III 640×480×16, 20 s intra na moście, ustawienia jak w p. 3f:

| | Przed | Po |
| --- | --- | --- |
| Kopie oddane oryginałowi | 168 z 325 | 1 z 328 |
| Klatki z `DrawPrimitives2` dłuższym niż 10 ms | 17 | 4 |
| Suma tych czekań | 828 ms | 126 ms |
| Klatki dłuższe niż 100 ms | 15 | 2 |
| Klatka średnio | 57,2 ms | 56,0 ms |

- **Co zostało:** 2–4 czekania po 17–42 ms na 20 s. W sprawdzonych przypadkach gra tworzy teksturę w pamięci, którą przed chwilą zwolniła, a układ jeszcze z niej rysuje. Przeniesienie jak w `texblt` by to usunęło; przy takiej liczbie nie warto.
- **Bloki stanów** (`STATESET`) nadal znaczą „lista używa wszystkiego” (pewne z kodu). Żadna z mierzonych gier tego nie pokazała.
- **Testy na Macu:** 9000 losowych gier bez złej tekstury. Gra z nową teksturą w każdej klatce i jednym zgubieniem śledzenia co 100 klatek: 300 z 300 kopii u oryginału przed poprawką, 5 po niej. Wykryte wszystkie 10 celowo wprowadzonych błędów.
- **Stabilność:** GTA III 55 s intra pod `D3DHANG.EXE`, 0 postojów.
- **Obraz:** 40 obrazów `D3DBENCH` identycznych co do bajtu, `BLTTEX` 0 złych pól. `ALPHA0` na poziomie szumu układu (sprawdzone przed zmianą limitu palet).
- **Inne gry bez zmian:** Half-Life 15,1 ms, Need for Speed III 25,9 ms (obie przed zmianą limitu palet), Carmageddon 2 21,4 ms, sześć testów gier z 3DMarka 2000 z różnicami do 0,2% (ten przebieg obejmuje też etap 5).

## 3h. Klatka z GTA III i kolejka liczona w klatkach (26.12.2026)

`gtarun.py -g` pomija intro i idzie pieszo do skraju miasta, więc to pomiar prawdziwej gry (zrzut ekranu przy każdym przebiegu). 640×480×16, ustawienia z Tecry.

**Błąd (pewny): `maxq` liczył listy, a nie klatki.** Oryginał zamyka listę także w trakcie klatki, gdy w buforze 3 MB zostaje mniej niż ok. 512 KB. Klatka z miasta ma 2,6 MB poleceń, więc dzieli się na dużą część i końcówkę ok. 6 KB. Przy `maxq=1`
`Flip` od razu uruchamiał końcówkę, a przedtem czekał, aż układ narysuje całą dużą część. Procesor i układ pracowały po kolei zamiast równolegle. Przy domyślnym `maxq=2` jedna lista mogła czekać, więc przy dwóch listach na klatkę błędu nie było widać.

**Poprawka (`kick_end` i `kick_trim` w `hal/kick.c`):** po `Flip` i po `Blt` na ekran sterownik liczy, na ile list podzieliła się klatka. Czeka tylko do chwili, w której rusza pierwsza lista najstarszej dozwolonej klatki.

| GTA III na skraju miasta | Przed, `maxq=1` | Przed, `maxq=2` | Po, `maxq=1` | Po, `maxq=2` |
| --- | --- | --- | --- | --- |
| Klatka średnio | **72,6 ms** (13,8 fps) | 48,2 ms (20,7 fps) | **51,6 ms** (19,4 fps) | 51,8 ms (19,3 fps) |
| Czekanie we `Flip` | 31 ms | 0 | 0 | 0 |
| Układ zajęty | 53% | 78% | 76% | 74% |
| Polecenia na klatkę | 134 KB | 147 KB | 159 KB | 156 KB |

Miejsca różnią się o kilka kroków, a sceny po poprawce są cięższe, więc dokładnie porównywalne są tylko kolumny „po”.

**Na co idzie czas układu.** Klatka z ulicy (`gtarun.py -c`, 16 551 trójkątów, 503 tys. słów listy, 2,7 mln pikseli, czyli dziewięć ekranów) odtworzona w wariantach przez `framerun.py`:

| Wariant | Czas układu |
| --- | --- |
| cała klatka | 41,3 ms |
| nożyczki 1×1 (sama lista i trójkąty) | 12,4 ms |
| bez trójkątów z mieszaniem | 21,3 ms |
| bez tekstur | 31,7 ms |
| bez mieszania (te same trójkąty) | 37,8 ms |
| obrócone wierzchołki (krótsza lista) | 41,0 ms |

- **Większość to piksele,** ok. 29 z 41 ms, przy tempie zbliżonym do zmierzonego maksimum układu z buforem Z.
- **Mieszanie jest potrzebne:** palety prawie wszystkich mieszanych tekstur mają przezroczystość, więc `texopaque` nic by tu nie dała.
- **Palety:** 334 wgrania po 6,8 µs, ok. 2,3 ms na klatkę. Tylko 5% powtarza poprzednią, więc pomijanie powtórzeń nic nie da.
- **Wniosek:** po stronie układu nie ma tu taniego zysku.

**Powrót do etapu 6.** W mieście `Flip` nie czeka, więc klatkę ogranicza procesor: gra 35 ms, `DrawPrimitives2` 15,8 ms (31%). Szacowałem, że własna pętla dwa razy szybsza od oryginału dałaby tu ok. 15%. Próba i profil w p. 3i pokazały, że to nieprawda: pętla jest tylko trzecią częścią tych 15,8 ms i nie da się jej wyraźnie przyspieszyć.

**Sprawdzone po poprawce:**
- **Testy na Macu:** 6000 losowych gier z klatkami z 1–3 list, wykryte wszystkie 11 celowo wprowadzonych błędów.
- **Dogrywanie tekstur w samej grze** (p. 3g mierzył tylko intro): 31 kopii w dwóch przebiegach po 6 s, wszystkie nasze, najdłuższe czekanie 1,3 ms.
- **Stabilność:** GTA III 75 s pod `D3DHANG.EXE`, w tym ulica i miasto, 0 postojów.
- **Obraz:** 40 obrazów `D3DBENCH` identycznych co do bajtu, `BLTTEX` 0 złych pól.
- **Bez zmian:** opóźnienia w `BLTLAG`, Half-Life 15,1 i 15,6 ms, Need for Speed III 25,6 ms, Carmageddon 2 27,9 ms przy 223 wywołaniach rysowania (na linii wcześniejszych przebiegów), 3DMark 2000: sześć testów gier bez regresji, a najcięższe lekko szybsze (Helicopter High 9,78 → 10,07 fps, Adventure High 23,02 → 23,18).
- **Przełączanie na pulpit:** Need for Speed III wraca z pulpitu poprawnie z wyścigu i z pauzy. Raz Tecra zawiesiła się przy przywracaniu tej gry, gdy przez błąd w kolejności pomiarów działały naraz trzy gry, a Carmageddon 2 zakończył się błędem. Przyczyna nieustalona; z jedną grą się nie powtórzyło (trzy próby). Niesprawdzone: DOS w pełnym ekranie przy grze w oknie.

## 3i. Próbna pętla trójkątów i profil procesora (26.12.2026)

**Wniosek: własna pętla trójkątów odpada.** Oryginał zapisuje trójkąty prawie tak szybko, jak przyjmuje je pamięć AGP. Warunek z etapu 6 (co najmniej 30% szybciej) nie jest spełniony.

**Próba.** `TRIBENCH.EXE` puszcza przez procedurę oryginału (0xB00F8F20) i przez naszą pętlę (`tools/tecra/bench/tri.c`) te same rysowania z zapisanych klatek (`mktri.py`). Słowa idą do nieużywanego bufora listy, układ nic nie dostaje. Nasza pętla
daje listę zgodną z zapisem słowo w słowo: 41 789 trójkątów z GTA III, Need for Speed III i 3DMarka 2000. W próbie na losowych wierzchołkach 84 z 576 zestawów formatu wychodzą inaczej niż w oryginale, pierwszy bez Z i bez tekstury; nie badano dlaczego.

| Klatka z miasta, 19 513 trójkątów | Wierzchołki w pamięci podręcznej | Wierzchołki poza nią |
| --- | --- | --- |
| Oryginał | **3,3 ms** | 9,2 ms |
| Własna pętla, zwykła | 4,3 ms | 7,3 ms |
| Własna pętla, wierzchołki pobierane blokami z wyprzedzeniem | 4,5 ms | 6,3 ms |
| Własna pętla, obrót wierzchołków (o 14% krótsza lista) | 3,3 ms | 7,5 ms |
| Sam zapis tylu słów do AGP, bez żadnej pracy | 3,0 ms | 3,0 ms |

W grze bliżej jest do pierwszej kolumny, bo `guard` czyta wszystkie wierzchołki tuż przed pętlą.

**Profil procesora.** `EIPPROF.EXE` co 1 ms zapisuje, gdzie jest główny wątek gry (`gtarun.py -g -p 0 -s 15 -e`, zestawienie `eipmap.py`). GTA III na skraju miasta, 11 855 próbek, milisekundy przeliczone z klatki 51,6 ms:

| Gdzie | Udział | Ok. ms na klatkę |
| --- | --- | --- |
| `D3D8.DLL`: przekształcanie wierzchołków, już na SSE | 38,6% | 19,9 |
| Gra | 24,2% | 12,5 |
| Oryginalny HAL | 22,7% | 11,7 |
| – w tym pętla trójkątów z zapisem wierzchołków | 10,7% | 5,5 |
| – w tym samo kopiowanie palet (jedna instrukcja `rep movsl`) | **6,0%** | **3,1** |
| Nasz HAL | 6,9% | 3,5 |
| – w tym `guard` | 3,3% | 1,7 |
| Dźwięk, system, DirectDraw | 7,8% | 4,0 |

- **Palety (pewne):** oryginał wysyła całą paletę, 256 wpisów, prawie przy każdej zmianie tekstury. W zapisanej klatce z miasta to ok. 575 palet. Każda leży w pamięci osobno, więc procesor przy każdej linii czeka na pamięć.
- **Ile da się odzyskać (pomiar poza grą):** paleta spoza pamięci podręcznej kosztuje 7,1 µs, a po wcześniejszym pobraniu całej (`prefetchnta`) 3,4 µs razem z tym pobraniem. To wynik dla palet leżących jedna za drugą; w grze nie dało to prawie nic (p. 3j). Obraz się nie zmienia. W zapisanych klatkach Need for Speed III i 3DMarka 2000 palet nie ma.
- **`guard`:** większość czasu to najpewniej czekanie na wierzchołki z pamięci. Pobieranie z wyprzedzeniem raczej nic nie da (p. 3j).

## 3j. Palety wczytywane z wyprzedzeniem: odrzucone (26.12.2026)

**Wniosek: w GTA III to 0,18 ± 0,09 ms na klatkę, ok. 0,4%, a nie szacowane 2–3%. Opcja nie weszła do HAL-a.**

**Próba.** Zanim HAL oddał strumień `DrawPrimitives2` oryginałowi, czytał po jednym słowie z każdej linii palet, które ten strumień ustawia. Poleceń ani list to nie zmienia, więc obraz zostaje ten sam.

**Poza grą wyglądało to dobrze.** `TRIBENCH.EXE` (z argumentem `-` mierzy same palety) puszcza całe strumienie: losowa kolejność palet, najpierw odczyt wierzchołków jak w `guard`, na końcu na zmianę paleta i trójkąty (900 bajtów wierzchołków na paletę, mniej więcej jak na skraju miasta w GTA III). Czas na paletę razem z całą resztą, w µs:

| Palet w strumieniu | 1 | 4 | 16 | 48 | 96 | 160 | 256 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Oryginał | 10,0 | 9,8 | 10,1 | 10,1 | 10,3 | 10,9 | 12,6 |
| `prefetcht0` | 9,5 | 9,3 | 9,7 | 9,8 | 10,0 | 10,9 | 12,7 |
| `prefetcht0` po odczycie z każdej strony | 6,9 | 7,0 | 7,7 | 7,8 | 8,2 | 10,7 | 13,8 |
| Zwykły odczyt każdej linii | 6,7 | 6,5 | 7,4 | 7,5 | 8,1 | 11,0 | 14,2 |

Pentium III pomija `prefetch`, gdy strony nie ma w TLB (prawdopodobne: po jednym odczycie z każdej strony ta sama instrukcja zaczyna działać). Przyda się przy każdej następnej próbie z `prefetch`.

**W grze.** GTA III na skraju miasta, dwa przebiegi po 24 s. Dwa osobne przebiegi, z opcją i bez niej, nie dają się porównać, bo ruch na ulicy jest losowy (77 i 139 wywołań na klatkę). Dlatego opcja była przełączana co 100–250 ms w trakcie jednego przebiegu, a czasy wywołań wyrównane regresją na bajty poleceń i wierzchołki.

| | Różnica z opcją |
| --- | --- |
| Pierwszy przebieg, 363 klatki | −0,20 ± 0,13 ms na klatkę |
| Drugi przebieg, 284 klatki | −0,18 ± 0,12 ms na klatkę |
| Razem | **−0,18 ± 0,09 ms** z ok. 50 ms |

- **Dlaczego tak mało (prawdopodobne):** samo wczytanie ok. 300 palet zajmowało w grze 1,0–1,1 ms, ok. 3,3 µs na paletę. Układ czyta w tym czasie listę i tekstury z tej samej pamięci, więc odczyty procesora trwają dłużej niż w próbie i zjadają prawie cały zysk.
- **Co z tego wynika:** 6% klatki na kopiowanie palet (p. 3i) to głównie zajęta pamięć. Bez zmniejszenia liczby wysyłanych palet nie da się go odzyskać, a ta sama paleta co poprzednio trafia się tylko w 2% przypadków.
- **`guard`:** z tego samego powodu pobieranie wierzchołków z wyprzedzeniem raczej też nic nie da (niesprawdzone).

## 3k. Przejście na pełnoekranowy DOS (26.12.2026)

Sprawdzone na Tecrze ze wszystkimi opcjami włączonymi (`kick`, `texblt`, `texup`, `alphazero`, `opaque`, `texopaque`, `maxq=1`): układ ani Windows ani razu się nie zawiesiły, a po powrocie program rysuje dalej poprawnie. Dwie drobne wady obrazu przy przejściu ma tak samo oryginalny sterownik.

**Próba.** `tools/tecra/dosswitch.py` uruchamia `BLTTEX.EXE` z opcją `l` (tekstury wgrywane w trakcie klatki, sprawdzana jest co szósta klatka i pierwsze cztery po powrocie) i w tym czasie otwiera pełnoekranowy program DOS `FSDOS.COM`, w trybie tekstowym albo 13h z ciągłym zapisem do pamięci VGA. `BLTTEX` odtwarza potem utracone powierzchnie, jak gra, i rysuje dalej.

| Sterownik | Przejścia przy oknie | Przejścia przy pełnym ekranie | Zawieszenia | Błędy obrazu po powrocie |
| --- | --- | --- | --- | --- |
| Nasz | 34 | 17 | 0 | 0 od drugiej klatki |
| Oryginał (`mode=orig`) | 21 | 11 | 0 | 0 od drugiej klatki |

- **Niedorysowana klatka tuż przed przejściem (pewne, tak samo w oryginale):** zanim DOS dostanie ekran, Windows na 20–700 ms oddaje mu pamięć VGA (G+0x56 bit 10). `DrawPrimitives2` i `Blt` oryginału zwracają wtedy sukces, ale nic nie rysują. W 7 przejściach trafiło to na 2 sprawdzane klatki z naszym sterownikiem i na 2 z oryginałem. Przepada też wgranie tekstury z tej chwili, ale zaraz potem gra i tak traci wszystkie powierzchnie.
- **Czarna pierwsza klatka po powrocie w pełnym ekranie (pewne, tak samo w oryginale):** 9 z 10 sprawdzonych powrotów z naszym sterownikiem i 6 z 6 z oryginałem. Od drugiej klatki obraz jest dobry, a w oknie to nie występuje. Ponowne `SetRenderTarget` po odtworzeniu powierzchni nie pomaga; przyczyna nieznana.
- **Czas powrotu** jest ten sam z obydwoma sterownikami: ok. 0,05 s w oknie, 1,8 albo 3,2 s w pełnym ekranie, licząc od oddania ekranu przez DOS.
- **Niesprawdzone:** prawdziwa gra zamiast programu testowego i opcja `e1` ([06](06-tryb-new.md)), domyślnie wyłączona.

## 4. Sprawdzanie

- **Testy na Macu** (`make -C hal test`): symulacja pierścienia list z etapem 1, te same losowe strumienie co dla `opaque` w etapie 3.
- **Na Tecrze po każdym etapie:** Carmageddon 2, GTA III, NFS3, Half-Life i oba testy gier 3DMarka, z opcją i bez niej. Do tego zrzuty, przełączenie na pulpit i z powrotem.
- **Zawieszenia:** etapy 1 i 2 zmieniają współbieżność, więc 60 s intro GTA III pod `D3DHANG.EXE` i pętla `GDISTRES` muszą przejść bez postoju.
- **Kryterium:** żadna gra nie zwalnia ponad rozrzut między przebiegami, a zysk różni się od tabeli najwyżej o jedną trzecią. Dopiero wtedy opcja może być domyślna.

## 5. Sprawdzone i odrzucone

Warianty klatek 3DMarka i NFS3 odtworzone w `FRAMEBENCH`:

| Pomysł | Wynik |
| --- | --- |
| Wycinanie pustych części tekstur (drzewa, dym) z trójkątów | Helicopter Medium 49,0 → 48,8–54,9 ms, NFS3 od −0,5 do +4,0 ms. Nowe krawędzie kosztują więcej niż oszczędzone piksele |
| Rysowanie od najbliższych | najwyżej ok. 2 ms w scenach 3DMarka, a wymagałoby zmiany kolejności z gry |
| Wyłączenie filtra trójliniowego, ditheringu, mgły | 0 ms w 3DMarku |
| Obracanie indeksów, żeby trójkąty dzieliły wierzchołki | 0–0,5 ms |
| Pominięcie Clear koloru | 1,7 ms w Adventure, ale sterownik nie wie, czy gra zamaluje cały ekran |

## 6. Narzędzia

- `python3 -I tools/tecra/nfs3/m2kgames.py NAZWA [-o opcja=wartość]`: same testy gier 3DMarka 2000, ok. 4 min; `-c` nagrywa klatki z teksturami.
- `python3 -I tools/tecra/nfs3/carmarun.py NAZWA [-o opcja=wartość]`: Carmageddon 2 Demo od startu do zamknięcia z pomiarem klatki, ok. 1 min.
- `python3 -I tools/tecra/nfs3/m2kframe.py KATALOG WZÓR -v 0,1,7`: klatka w wariantach dla `FRAMEBENCH.EXE`, z prawdziwymi teksturami (także z `nfsrun.py -t`).
- `ALPHA0.EXE` (`tools/tecra/bench/alpha0.c`): losowe klatki z mieszaniem, z opcją `alphazero` (z literą `o`: `texopaque`, z teksturami podmienianymi w klatce) i bez niej, porównanie obrazu i bufora Z; `t` mierzy czas, `s` włącza szablon.
- `BLTLAG.EXE` (`tools/tecra/bench/bltlag.c`): ile mija od początku klatki do jej pojawienia się na ekranie w grze pokazującej klatki przez `Blt`; `j` losowa praca procesora, `c` przez Clipper.
- `python3 -I tools/tecra/nfs3/framerun.py KATALOG NAZWA [obraz=0,3]`: puszcza je na Tecrze pod strażnikiem i porównuje obrazy z pierwszym wariantem.
