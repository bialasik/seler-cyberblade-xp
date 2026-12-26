# Direct3D w Need for Speed III: plan wdrożenia

25.12.2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL `new` + oryginał 6.50.6046

**Stan: kroki 1, 2 i 3a zrobione i zmierzone na Tecrze** (opcje `z16`, `maxq` i `opaque`; wyniki w p. 2a, 3a i 4a). Domyślnie działają `maxq=2` i `opaque=1`, a `z16` jest wyłączone (zmienia obraz). Tekstury do kroku 3b są policzone (p. 4b): zysk to 1,7–2,1 ms na klatkę. Krok 3b jest zrobiony jako opcja `texopaque`, domyślnie wyłączona ([46](46-plan-direct3d.md) p. 3d). Krok 4 czeka. Pomiary i podział czasu klatki są w [33, sekcja D9](33-plan-d3d.md). Tu jest
analiza kodu, który trzeba zmienić, i kroki z niej wynikające. Grę ogranicza układ, a nie procesor, więc plan
zmniejsza pracę układu (kroki 1 i 3) i opóźnienie obrazu (krok 2).

| Krok | Zmiana | Klatka zwykła / ciężka 16 bpp / start 32 bpp | Obraz | Wielkość zmiany |
| --- | --- | --- | --- | --- |
| dziś | | 35,2 / 44,6 / 60,6 ms | | |
| 1 | zgłaszać tylko 16-bitowy bufor Z | 28,8 / 35,6 / 52,0 ms | 0,03–0,05% innych pikseli | kilkanaście linii |
| 2 | najwyżej jedna klatka w kolejce | bez zmian; opóźnienie o połowę mniejsze | bez zmian | kilkadziesiąt linii |
| 3a | bez mieszania, gdy nie ma tekstury, a alfa = 255 | 27,0 / 33,8 / 47,6 ms | bez zmian | nowy plik, parser `DrawPrimitives2` |
| 3b | to samo dla nieprzezroczystych tekstur | granica 23,2 / 28,3 / 40,7 ms; zmierzone −1,3 do −2,4 ms w 16 bpp i −4,8 ms w 32 bpp ([46](46-plan-direct3d.md) p. 3d) | praktycznie bez zmian | śledzenie tekstur |
| 4 | gra ma pamiętać 16 bpp | 32 → 16 bpp to dziś 1,7 raza krótsza klatka | | poza sterownikiem |

Czasy zmierzone na odtworzonych klatkach (`FRAMEBENCH.EXE`), każdy krok razem z poprzednimi.

## 1. Co pokazała analiza kodu

Nasz HAL w Direct3D na razie tylko pośredniczy: `DrawPrimitives2` przechodzi do oryginału bez zmian, a `impl_flip`
przy żywym kontekście D3D też oddaje pracę oryginałowi (`hal/newhal.c`). Wszystko poniżej dotyczy więc zachowania oryginału.

| Miejsce | Jak działa | Znaczenie dla planu | Pewność |
| --- | --- | --- | --- |
| Opis urządzenia D3D | Stały wzorzec w danych oryginału. Każdy `DriverInit` kopiuje go do struktury `D3DHAL_GLOBALDRIVERDATA`, na którą wskazuje `DDHALINFO`. Pole `dwDeviceZBufferBitDepth` = 0x500 (16 i 32 bit) | Wystarczy zmienić jedno pole po `DriverInit`. Po wyłączeniu opcji następny `DriverInit` sam przywraca starą wartość | pewne |
| Lista `ZPixelFormats` | Osobna tabela dla DirectX 6 i nowszych: Z16, Z24S8, Z32 | Nie ruszać, bo gry szukają tam szablonu | pewne |
| Wybór w grze (`dx5a.dll`) | Bierze najgłębszy zgłoszony Z: 32, potem 24, potem 16. Głębi koloru nie sprawdza | Po kroku 1 gra sama weźmie Z16 | pewne co do kodu gry |
| Wyjątek dla `NFS3CLASS` | Zmienia tylko liczbę formatów tekstur (14) | Oryginał nie ma dla tej gry nic o Z ani o mieszaniu | pewne |
| Pierścień list | 4 bufory według licznika oryginału, ale w grze w kolejce stoją 3 zamknięte listy oprócz rysowanej (pomiar `GPUBUSY`, 25.12.2026). Flip zamyka bufor klatki i czeka tylko wtedy, gdy nie ma wolnego. Następny bufor startuje, gdy układ jest bezczynny, i tylko z wnętrza wywołania sterownika | Po powrocie z Flipa układ rysuje klatkę n−3, a n−2, n−1 i n czekają | pewne: kod, docs/05, a w grze każdy z 1064 Flipów czekał |
| `GetFlipStatus` i `GetBltStatus` oryginału | Przy kontekście D3D i listach pytanie o koniec Flipa albo blitu dostaje zawsze odpowiedź „gotowe”. Pytanie `CANFLIP` pokazuje trwający transfer listy, ale nie to, ile klatek czeka | Program nie widzi długości kolejki, więc skrócić ją musi sterownik. NFS3 i tak o to nie pyta (0 wywołań w pomiarach) | pewne |
| `DirectDrawLagFix` w grze | Woła `SetAppCompatData` z `DDRAW.DLL`, funkcję z nowszych Windows | W Windows 98 najpewniej nic nie robi; w pomiarach nie ma po niej śladu | prawdopodobne |
| `ALPHABLENDENABLE` | Zmienia bit 1 w kopii rejestru 0x2C04, wysyłanej przed najbliższym prymitywem | Wystarczy wstawić stan do strumienia poleceń, bez zaglądania w kontekst oryginału | pewne |
| **Dithering** | Przy włączonym mieszaniu oryginał gasi dithering (bit 0 rejestru 0x2C04) | **Po wyłączeniu mieszania dithering mógłby wrócić i zmienić obraz.** Krok 3 musi go jawnie gasić | pewne |
| Dane `DrawPrimitives2` | Z bufora poleceń oryginał bierze tylko adres, przesunięcie i długość | Można podać własną, poprawioną kopię | pewne |
| Wywołania z gry | 111–180 na klatkę, zwykle 78 B poleceń (najwięcej 5358 B) i ok. 35 wierzchołków; flagi 0x9, 0xC, 0x8, nigdy `EXECUTEBUFFER` | Kopiowanie jest tanie, a wierzchołki leżą w pamięci systemowej | pewne, zapis zdarzeń |

## 2. Krok 1: tylko 16-bitowy Z (`[new] z16=1`)

- W `new_init`, po każdym `DriverInit`: dla obu urządzeń wziąć `DDHALINFO.lpD3DGlobalDriverData`, sprawdzić `dwSize`
  (0xC0) i zostawić w `hwCaps.dwDeviceZBufferBitDepth` tylko `DDBD_16`. Nic nie robić, gdy tego bitu tam nie ma.
- Opcję czytać przy każdym `DriverInit`, tak jak `bus128`.
- Opcja zmienia obraz, więc zgodnie z zasadą projektu jest domyślnie wyłączona. Na Tecrze włączyć po teście.
- Reguła jest ogólna, bez rozpoznawania gry: działa na wszystkie gry, które wybierają Z z tego pola (DirectX 5 i starsze), także w 32 bpp.

**Sprawdzone:** runtime czyta to pole po naszej zmianie. `ZCAPS.EXE` z `z16=1`: interfejsy DirectX 5, 6 i 7 podają `dwDeviceZBufferBitDepth`
= 0x400 zamiast 0x500, a lista formatów (Z16, Z24S8, Z32) jest bez zmian. Po wyłączeniu opcji następny program widzi znów 0x500.

**Wpływ na inne gry** (odczytany z kodu `D3DIM.DLL`, `D3DIM700.DLL`, `DDRAW.DLL` i `D3D8.DLL` z Tecry oraz gier; pole i lista sprawdzone też na Tecrze):

| Gry | Skąd biorą Z | Skutek opcji | Pewność |
| --- | --- | --- | --- |
| DirectX 6, 7 i 8 | z listy `ZPixelFormats`. Runtime sięga po pole tylko wtedy, gdy sterownik listy nie poda, a nasz podaje | żaden: Z24S8, Z32 i szablon zostają, zysku też nie ma | pewne co do runtime'u |
| DirectX 5 i starsze, biorące najgłębszy Z (32, 24, 16) | z pola | Z16. Tak wybierają NFS3 (`dx5a.dll`), Carmageddon 2 Demo (`d3d.bdd`, `hardware_d3d.bdd`) i dwa dema 3dfx (`race.exe`, `wiz.exe`) | pewne co do kodu gier |
| DirectX 5 i starsze, biorące Z16 | z pola albo na stałe | żaden | pewne |

- Runtime nie porównuje bufora Z z tym polem: `CreateDevice` i zmiana celu sprawdzają tylko głębię koloru. Utworzenie Z24 albo Z32 działa więc dalej.
- **Dokładność.** Przy bliskiej płaszczyźnie 1 m i dalekiej 1000 m krok Z16 to 4 cm w odległości 50 m, 15 cm w 100 m i 1,4 m w 300 m. Przy
  bliskiej 0,1 m jest ok. 10 razy większy. Powierzchnie leżące bliżej siebie mogą migotać: znaki na drodze, dalekie budynki, symulatory lotu.
- **Zysk** mają gry, które ogranicza wypełnianie. Zmierzony tylko w NFS3. W OpenGL ten sam układ przyspiesza w 32 bpp z 15,5 do 21,3 fps (Quake 3,
  1024×768, Z24S8 → Z16, [42](42-opengl-32bpp.md)). Bufor zajmuje w 1024×768 1,5 MB zamiast 3 MB, więc zostaje więcej miejsca na tekstury.
- **Odrzucone: zależność od głębi koloru** (Z16 tylko w 16 bpp). Gra może odczytać pole, zanim ustawi swój tryb, i wynik zależałby
  od głębi pulpitu (prawdopodobne).

**Ryzyko:** migotanie dalekich powierzchni w części gier DirectX 5. Gra, która przyjmuje wyłącznie 32-bitowy Z, może nie wystartować; w sprawdzonych
nie ma takiej. Zanim opcja stanie się domyślna, przejść NFS3 i Carmageddon 2 Demo (stara ścieżka) oraz 3DMark 2000 (nowa, ma być bez zmian).

## 2a. Wyniki w grze (25.12.2026)

NFS3, 1024×768×16, `nfsrun.py` (ta sama trasa, auto na starcie 5 s, potem gaz 8 s), układ zajęty w 99,1–99,7% próbek:

| Opcje | Start | Jazda | Flip (czekanie), start |
| --- | --- | --- | --- |
| stary HAL | 35,6 ms | | 22,8 ms |
| bez opcji | 36,3 ms (27,5 fps) | 34,7 ms (28,8 fps) | 22,7 ms |
| `z16=1` | 29,8 ms (33,6 fps) | 28,3 ms (35,3 fps) | 16,3 ms |
| `maxq=1` | 36,0 ms (27,7 fps) | 33,8 ms (29,6 fps) | 24,7 ms |
| obie | 29,8 ms (33,6 fps) | 28,3 ms (35,4 fps) | 17,4 ms |

W 1024×768×32 obie opcje skracają klatkę na starcie z 60,4 do 52,9 ms (plan: 52,0), a w jeździe z 59,5 do 51,3 ms. Opóźnienie spada tam z ok.
300 do ok. 105 ms.

Inne programy, obie opcje wobec żadnej:

| Program | Wynik | Uwagi |
| --- | --- | --- |
| 3DMark 2000 (DirectX 7, Z16, 1024×768×16) | 1664 wobec 1668 punktów (−0,2%) | bez opcji tyle samo co stary HAL |
| Carmageddon 2 Demo (DirectX 5, 640×480×16) | układ zajęty 25,8 wobec 33,6% czasu, klatka 34,8 wobec 39,9 ms | miejsce startu jest losowe, więc czasy klatek tylko orientacyjne; obraz poprawny |

Carmageddon 2 kończy się przy wychodzeniu błędem programu pod tym samym adresem z opcjami i bez nich. Przełączenie NFS3 z wyścigu na pulpit
i z powrotem działa. Strażnika `GPUWD.EXE` nie użyto: przy kontekście D3D nic nie robi, a układ resetuje wtedy sam oryginał.

Zapowiadane 28,8 ms wyszło jako 29,8 ms, w granicach przyjętych 10%. Przeciwnicy i moment startu różnią się trochę między przebiegami, więc
różnice poniżej 1 ms nic nie znaczą. Na zrzutach nie widać błędów obrazu.

## 3. Krok 2: krótsza kolejka (`[new] maxq=N`)

- W `impl_flip`, po powrocie Flipa oryginału przy żywym kontekście D3D i włączonych listach: policzyć bufory zamknięte, a
  jeszcze nieuruchomione (od `RVA_KICKBUF` do `RVA_CURBUF`), i uruchamiać kolejne funkcją oryginału (RVA 0xE9A4), aż zostanie
  ich najwyżej `N − 1`. Ta funkcja sama czeka na bezczynność układu.
- `N` = 1: układ rysuje bieżącą klatkę, nic nie czeka. `N` = 4 albo 0: jak w oryginale. Brak opcji: 2 (p. 3a).
- Adresy są znane tylko dla HAL-a 6.50.6046, więc obowiązuje ta sama kontrola wersji co dla reszty trybu `new`.

Przed pomiarem symulacja zakładała 4 klatki od wejścia do obrazu. Naprawdę jest ich 5, więc zysk jest większy niż w pierwszej wersji planu.
Opóźnienie liczone od powrotu z Flipa do końca rysowania następnej klatki, z długości kolejki i czasu klatki:

| Przebieg (start wyścigu, 1024×768×16) | Klatka | Listy czekające po Flipie | Klatek do obrazu | Opóźnienie |
| --- | --- | --- | --- | --- |
| bez opcji | 36,3 ms | 3 | 5 | ok. 180 ms |
| `maxq=1` | 36,0 ms | 0 | 2 | ok. 72 ms |
| `z16=1`, `maxq=1` | 29,8 ms | 0 | 2 | ok. 60 ms |

W żadnej z 1052 klatek procesor nie pracował dłużej niż układ, dlatego krótsza kolejka nic tu nie kosztuje.

**Ryzyko:** w grach, w których procesor co jakiś czas pracuje dłużej niż układ, `maxq=1` odbiera zapas i może obniżyć fps. W 3DMark 2000
`z16=1` i `maxq=1` razem kosztują 0,2%.

**GTA III, czyli gra ograniczana przez procesor** (25.12.2026, te same 30 s intro, `gtarun.py -s 30 -p 3`, po dwa przebiegi w kolejności
bez, z, z, bez; `z16`, `opaque` i `texup=2` włączone):

| | bez `maxq` | `maxq=1` |
| --- | --- | --- |
| Średnia klatka | 34,17 i 34,17 ms | 34,27 i 34,27 ms (+0,3%) |
| Klatki dłuższe niż 45 ms | 6 i 6 | 7 i 7 |
| Flip, średnio | 1,3 ms | 2,0–2,3 ms |
| Próbki z więcej niż jedną listą czekającą na układ | 14–18% | 0% |

Prawie cały koszt przypada na jedną trzysekundową scenę, w której i tak ogranicza układ (38,5 → 39,2 ms). Gra ma limit 30 fps i przez ok. 20
z 30 s trzyma się tej granicy, więc pomiar nie mówi, ile `maxq` kosztuje w grze ograniczanej przez procesor, która limitu nie ma. To pokazał 3DMark 2000.

## 3a. Dlaczego domyślnie `maxq=2` (25.12.2026)

3DMark 2000, 1024×768×16, bez vsync i bez limitu klatek. Suma punktów prawie się nie zmienia, ale pojedyncze testy tak:

| Test | `maxq=0` (2 przebiegi) | `maxq=1` (5 przebiegów) | `maxq=2` (1 przebieg) |
| --- | --- | --- | --- |
| Wynik ogólny | 1668, 1668 | 1662–1664 | 1668 |
| Helicopter, High Detail | 9,7 fps | 9,4–9,5 fps | 9,7 fps |
| Adventure, High Detail | 23,2–23,3 fps | 23,0–23,1 fps | 23,3 fps |
| 32MB Texture | 68,3 fps | 64,6–65,2 fps | 67,5 fps |

`maxq=1` zabiera więc 2–5% tam, gdzie procesor co jakiś czas pracuje dłużej niż układ. Jedna klatka zapasu (`maxq=2`) prawie całkiem to usuwa
(zostaje 1% w teście tekstur). „CPU Speed” nie jest w tabeli, bo zależy też od `guard` i waha się między przebiegami.

| NFS3 1024×768×16, `z16` i `opaque` | Klatka na starcie | Jazda | Klatek do obrazu | Opóźnienie na starcie |
| --- | --- | --- | --- | --- |
| `maxq=0`, wyliczone dla tej samej klatki | | | 5 | ok. 140 ms |
| `maxq=2` | 27,8 ms | 25,6 ms | 3 | ok. 84 ms |
| `maxq=1` | 28,2 ms | 26,0 ms | 2 | ok. 56 ms |

Te czasy są z `z16=1`. Z samymi ustawieniami domyślnymi (`opaque=1`, `maxq=2`, `z16=0`) start wyścigu trwa 34,3 ms (29,2 fps), a jazda 32,0 ms (31,2 fps); bez żadnej z opcji start trwa 36,3 ms (27,5 fps).

GTA III, 20 s intro: 34,68 ms z `maxq=2`, 34,68–34,73 ms z `maxq=1`. Kto woli najmniejsze opóźnienie, wpisuje `maxq=1` w `HAL.INI`; zakładka tę wartość zachowuje.

## 4. Krok 3: bez zbędnego mieszania (`[new] opaque=1`)

**Krok 3a jest zrobiony.** Parser poleceń jest w `hal/dp2.c` (bez Windows), wywołanie
w `hal/newhal.c` (`impl_dp2`). Oryginał dostaje poprawioną kopię poleceń gry.

1. **Stan na wejściu** HAL czyta z kontekstu oryginału przy każdym wywołaniu, zamiast śledzić go między wywołaniami. Dzięki temu bloki
   stanów, błędy i przerwane wywołania nie mogą go rozjechać z tym, co naprawdę ma oryginał. W obrębie strumienia śledzi go parser.
2. **Mieszanie jest zbędne**, gdy to `SRCALPHA`/`INVSRCALPHA`, polecenie rysuje trójkąty, wszystkie ich wierzchołki mają alfę 255,
   wygładzanie krawędzi (`EDGEANTIALIAS`) jest wyłączone, a:
   - 3a: stopień 0 nie ma tekstury albo ma `COLOROP=DISABLE`. Oryginał wyłącza wtedy całe teksturowanie (pewne, z kodu), więc alfa
     piksela to alfa wierzchołków;
   - 3b: tekstura nie ma tekseli z alfą mniejszą od pełnej, a operacja alfa to wybór albo mnożenie.
3. **Przed takimi trójkątami** parser wstawia `ALPHABLENDENABLE=0` i `DITHERENABLE=0`. Wartości gry przywraca przed pierwszym innym
   rysowaniem, przed każdym poleceniem innym niż zmiana stanu i na końcu wywołania.
4. **Strumień idzie bez zmian**, gdy jest w nim nieznane polecenie albo blok stanów, przy fladze `EXECUTEBUFFER`, przy wierzchołkach
   w pamięci karty lub AGP (wolny odczyt) i gdy kopia nie mieści się w 64 KB.
5. **Podmiana to samo przesunięcie** `dwCommandOffset` względem powierzchni poleceń. Po powrocie pola wracają, a `dwErrorOffset`
   jest przeliczany na strumień gry.

W zapisanych klatkach NFS3 niebo i ziemia to 31–32 trójkąty w dwóch grupach, 0,59–0,79 ekranu, bez tekstury i bez bufora Z. Przejście
do grup z teksturą i tak zmienia rejestr 0x2C04, więc wstawki nie dokładają układowi pracy.

`make -C hal test` porównuje 200 000 losowych strumieni z ich poprawionymi kopiami w prostym interpreterze: te same rysowania, ten sam
stan na końcu, mieszanie wyłączone tylko tam, gdzie wolno. Liczniki (zmienione i pominięte wywołania) pokazuje `d3dprof.py`.

Test alfa zostaje bez zmian. Bufor kopii musi leżeć w sekcji wspólnej, bo HAL działa w wielu procesach, a dostęp chroni Win16Mutex.

**3b dodatkowo:** alfę tekstur sprawdzać po ich zmianie (`Blt`, `Lock`/`Unlock`, polecenie `TEXBLT`) i zapamiętywać wynik przy uchwycie
z `CreateSurfaceEx`. Pamięć karty czyta się wolno, więc raz na teksturę, najlepiej ze źródła przy wgrywaniu. Zysk w tabeli na początku
zakładał, że wszystkie tekstury 1555 i 8888 są nieprzezroczyste. Ile jest ich naprawdę, podaje p. 4b.

## 4a. Wyniki kroku 3a (25.12.2026)

NFS3 1024×768, `nfsrun.py`, ten sam HAL, `z16=1` i `maxq=1` w obu przypadkach:

| Scena | `opaque=0` | `opaque=1` | Różnica | Plan |
| --- | --- | --- | --- | --- |
| 16 bpp, start | 29,6 ms (33,8 fps) | 27,9 ms (35,8 fps) | −1,7 ms | −1,8 ms |
| 16 bpp, jazda | 28,6 ms (34,9 fps) | 26,9 ms (37,2 fps) | −1,7 ms | |
| 32 bpp, start | 52,7 ms (19,0 fps) | 48,8 ms (20,5 fps) | −3,9 ms | −4,4 ms |
| 32 bpp, jazda | 51,5 ms (19,4 fps) | 47,4 ms (21,1 fps) | −4,1 ms | |

Zmieniane są ok. 2 ze 130–190 wywołań `DrawPrimitives2` na klatkę, żadne nie zostało pominięte ani uznane za nieznane. Sam callback
trwa o 0,15–0,25 ms na klatkę dłużej, ale procesor i tak czeka na układ.

**Obraz bez zmian (pewne, 16 bpp).** Trzy klatki zapisane z gry z `opaque=1` odtworzone w `FRAMEBENCH` tak, jak wysłał je HAL, i z przywróconym
mieszaniem dają ten sam obraz i bufor Z co do bajtu (tekstury w teście są białe), a układ potrzebuje 28,0 zamiast 29,9 ms. Ten sam test z włączonym ditheringiem
daje inny obraz, więc gaszenie `DITHERENABLE` jest konieczne. W zapisie list niebo i ziemia mają 0x2C04 = 0x028481C0 zamiast 0x028481C2, a linie wskaźników
bez tekstury zostają przy mieszaniu.

| Inne programy | Wynik |
| --- | --- |
| 3DMark 2000 (1024×768×16) | 1664 punkty z opcją i 1664 bez niej |
| Carmageddon 2 Demo | 0 zmienionych wywołań: gra nie rysuje takich trójkątów; obraz poprawny, błąd przy wychodzeniu jak bez opcji |

Przełączenie NFS3 z wyścigu na pulpit i z powrotem działa, a opcja działa po nim dalej.

## 4b. Ile tekstur jest naprawdę nieprzezroczystych (25.12.2026)

`nfsrun.py -t` zapisuje w wyścigu listy klatek i całą pamięć karty (`FBDUMP.EXE`, tylko odczyt), a `texalpha.py` sprawdza alfę każdego
teksela tekstur, z których rysowała gra. NFS3 1024×768×16, Hometown, `z16`, `maxq` i `opaque` włączone. Pole w ekranach na klatkę, tylko trójkąty
z teksturą, mieszaniem `SRCALPHA`/`INVSRCALPHA` i alfą wierzchołków 255:

| Tekstury | Start (48 klatek) | Jazda, miejsce 1 (33) | Jazda, miejsce 2 (51) |
| --- | --- | --- | --- |
| 1555, wszystkie teksele nieprzezroczyste | 0,55 (11 tekstur) | 0,53 (28) | 0,54 (4) |
| 1555 z wycięciami (alfa tylko 0 albo 1) | 0,25 | 0,39 | 1,00 |
| 8888 z alfą pośrednią | 0,03 | 0,19 | 0,61 |
| 4444 z alfą pośrednią | 0,01 | 0,01 | 0,01 |

- **Nieprzezroczyste są tylko tekstury 1555**, w każdym miejscu ok. 0,55 ekranu. Wszystkie użyte tekstury 8888 i 4444 mają alfę pośrednią.
- **Wycięcia muszą zostać przy mieszaniu.** Test alfa (większe od 0) odrzuca puste teksele, ale filtr daje na brzegach alfę pośrednią. Bez mieszania
  brzegi drzew i płotów zrobiłyby się twarde. Kawałki tych tekstur bez wycięć to 0,02–0,05 ekranu, więc śledzenie części tekstury się nie opłaca.
- Żadna z tekstur użytych z takim mieszaniem nie zmieniła się między dwoma odczytami pamięci w ciągu kilku sekund.

**Zysk** zmierzony w `FRAMEBENCH` na klatkach z tych zapisów, z mieszaniem wyłączonym dokładnie przy nieprzezroczystych teksturach:

| Klatka 16 bpp | Dziś | Krok 3b | Różnica | Krok 3b i bez testu alfa |
| --- | --- | --- | --- | --- |
| start | 24,7 ms | 22,6 ms | −2,1 ms (−8,6%) | 22,6 ms |
| jazda, miejsce 1 | 28,3 ms | 26,3 ms | −2,0 ms (−7,2%) | 26,3 ms |
| jazda, miejsce 2 | 34,9 ms | 33,1 ms | −1,7 ms (−5,0%) | 33,1 ms |

To ok. połowy górnej granicy. Wyłączenie testu alfa nic nie dodaje, więc zostaje. Dodatkowych zmian stanu jest 4–83 na klatkę i są już wliczone. W 32 bpp
nie mierzone; w kroku 3a zysk był tam 2,3 raza większy.

**Droga tekstur na kartę:** przy ładowaniu wyścigu gra tworzy 261 powierzchni i robi 518 wywołań `Blt` (średnio 229 µs), a `Lock` ani razu.
Czas pasuje do kopiowania procesorem z pamięci systemowej (prawdopodobne; pamięć źródła nie była odczytana). Alfę można więc sprawdzać w źródle, w `impl_blt`, bez wolnego czytania karty (16 MB
trwa 2,6 s). Zapis przez `Lock` albo `TEXBLT` ma teksturę po prostu cofać do „nie wiadomo”, czyli rysowania z mieszaniem.

**Zalecenie:** robić 3b, ale z warunkami z p. 4c. Zysk w NFS3 jest podobny do 3a (1,7 ms), reguła jest ogólna, a przy braku pewności obraz zostaje jak dziś.

## 4c. Koszt w innych grach: warunki dla opcji `opaque`

Rozwiązanie ma być szybkie w każdej grze, nie tylko w NFS3. Dotychczasowe dane:

- **Koszt kroku 3a:** 1,1–1,2 µs na wywołanie `DrawPrimitives2` (NFS3: 0,14 ms przy 131 wywołaniach, 0,22 ms przy 185). Gra z tysiącem wywołań na klatkę
  zapłaciłaby ok. 1,2 ms procesora (wyliczone). Gdy ogranicza ją procesor, to czysta strata, bo krótsza praca układu nic tam nie daje.
- **Gry DirectX 7 i 8 wgrywają tekstury także poleceniem `TEXBLT`** w strumieniu `DrawPrimitives2` (kod wysyłający je jest w `D3DIM700.DLL` i `D3D8.DLL`, pewne; które
  gry i jak często, nie zmierzone). Samo sprawdzanie w `impl_blt` dałoby im zero zysku.
- **Gry dogrywające tekstury w trakcie jazdy** (np. GTA III) płacą za sprawdzanie w czasie gry, a nie przy ładowaniu.

Warunki dla 3b:

1. **Samoczynne wyłączanie:** gdy przez kilkadziesiąt klatek nic nie dało się zmienić, HAL przestaje sprawdzać i próbuje ponownie co kilka sekund. Wolno to zrobić w każdej
   chwili, bo stan jest czytany z kontekstu oryginału przy każdym wywołaniu.
2. **Najpierw format:** tekstury bez alfy (565, X888) są nieprzezroczyste z definicji, bez czytania tekseli.
3. **Limit na klatkę:** po przekroczeniu ustalonej liczby KB kolejne tekstury dostają „nie wiadomo”. Tekstura zmieniana wielokrotnie nie jest już sprawdzana.
4. **Obie drogi wgrywania:** `Blt` i `TEXBLT`, zawsze ze źródła w pamięci systemowej, nigdy z karty.
5. **Kryterium:** w grze ograniczanej przez procesor klatka z `opaque=1` nie dłuższa niż bez niej (w granicach rozrzutu), największa klatka też. Sprawdzić na GTA III
   (DirectX 8, zainstalowana na Tecrze), 3DMark 2000 i Carmageddon 2 Demo.

GTA III zmierzona ([45](45-gta3-zaciecia.md) p. 5): ogranicza ją procesor, a `opaque` nie znalazła w niej ani jednego trójkąta do zmiany. Krok 3b nie dałby jej nic, więc jego
koszt musi być bliski zera.

## 4d. `opaque` sama się wyłącza i jest domyślnie włączona (25.12.2026)

`dp2_gate_*` w `hal/dp2.c`. HAL liczy w oknie 8 Flipów wywołania `DrawPrimitives2` i pole trójkątów, w których wyłączył mieszanie. Gdy na wywołanie wypada mniej niż
512 pikseli, zysk układu (ok. 3 ns na piksel) jest mniejszy niż koszt sprawdzania (ok. 1,2 µs), więc sprawdzanie śpi przez 128 Flipów, a potem próbuje przez jedno okno.
Okno bez wywołań o niczym nie rozstrzyga. Bez Flipów (gra w oknie) okno ma 16 384 wywołania, a przerwa jest 16 razy dłuższa. Obraz jest w obu stanach ten sam.

| | `opaque=0` | `opaque=1` | Sprawdzanie śpi |
| --- | --- | --- | --- |
| NFS3 1024×768×16, start | 29,6 ms | 28,2 ms | 0% klatek |
| NFS3 1024×768×16, jazda | 27,2 ms | 26,0 ms | 0% klatek |
| GTA III, 20 s intro, po dwa przebiegi | 34,73 i 34,68 ms | 34,71 i 34,71 ms | 93–95% klatek |
| 3DMark 2000 (`maxq` 0 i 2) | 1668 | 1668 | nie mierzone |

W NFS3 sprawdzanie kosztuje 0,7 µs na wywołanie, w GTA III koszt ginie w rozrzucie między przebiegami.

**Obraz w 32 bpp też bez zmian (pewne).** Same trójkąty bez tekstury z sześciu klatek NFS3, odtworzone w `FRAMEBENCH` z mieszaniem i bez niego, dają ten sam obraz co do
bajtu, a układ potrzebuje o 2,8–4,5 ms mniej. Pełnych klatek nie da się tak porównać: ta sama lista odtworzona dwa razy różni się sama od siebie o 20–59 pikseli.

Warunki z p. 4c dla kroku 3a są więc spełnione. Krok 3b może używać tej samej bramki.

## 5. Krok 4: powrót gry do 32 bpp

Wybór 16 bpp zapisuje się przy wyjściu w `config.dat` (0x16AC = 16), ale po następnym starcie jest tam znów 32. Miejsce w `nfs3.exe`,
które to zmienia, jest nieznane. Najprostsza próba: sprawdzić plik tuż po starcie i po wejściu do menu Graphics. Do tego czasu
wybierać 1024×768×16 w menu przy każdym uruchomieniu.

## 6. Kolejność i sprawdzanie

1. Kroki 1 i 2 razem w jednym wydaniu HAL-a, jako osobne opcje. Jeden restart Windows.
2. Krok 3a, potem policzenie tekstur (zrobione), potem 3b.

Po każdym kroku, z opcją włączoną i wyłączoną:

- NFS3 w 16 i 32 bpp: `d3dprof.py` (czas klatki, czekanie w Flip, czas `DrawPrimitives2`), nagrany fragment listy i zrzut ekranu.
- 3DMark 2000 i `D3DBENCH`: bez spadku. Obraz bez różnic, poza opcją `z16`.
- Wyjście z gry, ponowne uruchomienie, przełączenie na pulpit i z powrotem.

Krok jest przyjęty, gdy zmierzona klatka w grze zgadza się z tabelą na początku co najwyżej o 10%.

## 7. Odrzucone

- **Mipmapy tworzone przez sterownik:** 1,1–1,7 ms, inny obraz, więcej pamięci.
- **Krótsza geometria i mniej zapisów stanu:** cała geometria ze stanem to 1,1–2,5 ms.
- **Mniejszy koszt procesora:** nie on ogranicza, a `DrawPrimitives2` zajmuje 1,5–2,4 ms na klatkę.
- **Pominięcie Clear koloru:** 1,7–3,6 ms, ale sterownik nie wie z góry, że gra zamaluje cały ekran.
- **Własny `DrawPrimitives2` od zera** (N3 w [06](06-tryb-new.md)): powyższe kroki dają zysk bez niego.
