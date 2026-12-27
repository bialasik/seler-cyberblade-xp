# Direct3D na CyberBlade XP: analiza i plan przyspieszenia

19.12.2026 · Tecra 8200, 1023:9910 rev. 63h, Win98 SE, HAL 6046 w trybie `new`
(D3D w całości w oryginale Tridenta, nasz pośrednik tylko mierzy i obsługuje 2D).

**Wniosek.** W pełnym ekranie 1024×768 Direct3D czeka na układ: w 3DMark 2000 aplikacja
stoi w `Flip` (wolne miejsce w kolejce klatek) przez 53–74% czasu każdego testu. To nie znaczy,
że układ pracuje na granicy swoich możliwości. Część jego pracy zależy od tego, jak sterownik
go ustawia i karmi: gdzie leżą bufory, w jakim formacie idą trójkąty, skąd układ pobiera listy,
jak robi Clear. Odczyt rejestrów (punkt 2) pokazał, że w Tecrze układ jest taktowany niżej niż
w danych katalogowych, a jego surowe możliwości są blisko TNT2 M64. Tymczasem w 3DMark jest
15–20% za M64, a w OpenGL nasz ICD doszedł do poziomu M64 (docs/28). Ta różnica to przestrzeń,
którą może odzyskać sterownik. Największe znaki zapytania to wolne przygotowanie trójkąta
w układzie i niewykorzystane pasmo pamięci przy teście Z. Oba trzeba najpierw zmierzyć własnymi
listami (etap D0), bo mogą wynikać z ustawień, a nie z krzemu.

## 1. Co wiemy (pomiary)

| Fakt | Wartość | Pewność, źródło |
| --- | --- | --- |
| 3DMark 2000, 1024×768×16, Z16, potrójny bufor | 1668 pkt (TNT2 M64 na podobnym P III: ok. 1900–2000) | pewne / szacunek, docs/06 |
| Czas w `Flip` (czekanie na układ) w testach 3DMark | 53–74% czasu, łącznie 38,0 s z 81,6 s | pewne, `udp-20261219-195423.bin` |
| Czas procesora w `DrawPrimitives2` | 4–12% czasu, śr. 23 µs, 374 B komend, 143 wierzchołki | pewne, ten sam zapis |
| Kolejka klatek w pełnym ekranie | do 4 klatek, DP2 i Clear nie czekają | pewne, docs/05 |
| Wypełnianie 16 bpp (GLBENCH p): sam kolor / Z / jedna tekstura / dwie tekstury z Z | 260 / 123 / 151 / 69 Mpix/s | pewne, docs/09 |
| Wypełnianie 16 bpp w D3D (D3DBENCH): bez Z i tekstury / z teksturą / z Z | 221 / 123 / 97 Mpix/s | pewne, docs/05 |
| Pusta klatka D3DBENCH z Clear i Flip 640×480 | 1,84 ms | pewne, sam Clear zmierzony w D0.4 |
| Trójkąt bez tekstury: 2×2 px / 10×10 px | 0,46–0,68 µs / 1,18 µs | pewne, docs/05 D2 |
| Trójkąt 10×10 w paskach (6 słów zamiast 16) | 1,18 µs, bez zmiany | pewne, docs/05 D2 |
| Pobieranie listy komend z AGP | 23 ns na słowo (174 MB/s), narzut listy 7 µs | pewne, LISTTEST |
| Trójkąt listy bez wspólnych wierzchołków | 16 słów (3 × 5 + komenda); z ponownym użyciem 6 | pewne, capdec `cap-d3d.bin` |
| AGP | 4× z SBA, kolejka 32 żądań (maksimum mostka), bez fast writes | pewne, `AGPINFO.EXE` |
| Zmiana tekstury | 1,7–2,2 µs | pewne, docs/05 |
| Wierzchołki | zawsze z pamięci systemowej, kopiowane przez CPU do listy (ścieżka B) | pewne, docs/05 |

## 2. Konfiguracja układu w Tecrze (odczyt rejestrów, 19.12.2026)

`VGAREGS.EXE` (tylko odczyt, `work/results/d3d/vgaregs.txt`) i kod `.drv`/mini-VDD.

| Co | Odczyt | Znaczenie | Pewność |
| --- | --- | --- | --- |
| Zworki pamięci GR B8 | 0x74 | bit 4 = 1: wewnętrzna szyna 64-bit; bit 3 = 0: bez drugiego portu pamięci | pewne co do kodu `.drv`, znaczenie bitów prawdopodobne |
| 0x2126 | 0x01 | bit 1 (szyna 128-bit) zgaszony | pewne |
| Zegar pamięci SR16/SR17 | 0xD7 / 0x84 | (215 + 8) × 14,318 / ((4 + 2) × 2²) ≈ 133 MHz | prawdopodobne: ten sam wzór na SR18/SR19 daje 65,0 MHz, zegar obrazu 1024×768@60 |
| CR28 bity 0–2 | 3 | w X.org 120 MHz, ale tylko dla układów z SGRAM | do sprawdzenia, czy dotyczy 9910 |
| Zegar silnika | 133 MHz | równy zegarowi pamięci: sam rasteryzator robi 1,99 piksela na takt ([40](40-potoki-i-szyna.md)) | pewne |

**Sterownik nie obcina tu układu.** `.drv` ustala szerokość szyny i drugi port na podstawie zworek
GR B8 (przełączniki rejestru `InternalBusIs128` i `EnableDualPort` z docs/03 są w praktyce
nadpisywane przy starcie), mini-VDD robi to samo na podstawie CR5D. `ZDualPort` i `TDualPort`
w HAL-u dotyczą powierzchni powyżej 16 MB od początku pamięci karty, której w Tecrze nie ma
(prawdopodobne). `EnableAGPAdjust` nie ma w rejestrze Tecry. Zegarów nie zmieniamy (CLAUDE.md).

**Dane katalogowe a Tecra.** 332 Mpix/s, 1328 Mtex/s i szyna 128-bit opisują desktopowy
Blade XP przy 166 MHz. Tecra ma 64-bit i ok. 133 MHz: szczyt 266 Mpix/s i 1,06 GB/s.

| | CyberBlade XP w Tecrze | TNT2 M64 |
| --- | --- | --- |
| Potoki × zegar | 2 × ok. 133 MHz (prawdopodobne) | 2 × 125 MHz |
| Wypełnianie szczytowe | ok. 266 Mpix/s | 250 Mpix/s |
| Pamięć | 64 bit × ok. 133 MHz SDR = 1,06 GB/s | 64 bit × 143–150 MHz = 1,14–1,2 GB/s |

Na papierze oba układy są blisko siebie, z lekką przewagą M64 w pamięci (7–12%). Wcześniejsze
zdanie, że przewaga TNT2 w 3DMark „wynika z układu”, było za mocne: z liczb wynika najwyżej
kilka procent różnicy w pamięci. Resztę może tłumaczyć sterownik.

**Gdzie układ jest wykorzystany, a gdzie nie** (pasmo liczone przy 1,06 GB/s, 16 bpp):

| Praca | Pomiar | Wykorzystanie | Wniosek |
| --- | --- | --- | --- |
| Sam kolor | 260 Mpix/s, 520 MB/s | ok. 98% z 2 pikseli na takt | potoki pracują pełnym tempem |
| Z test i zapis | 123 Mpix/s × 6 B = 738 MB/s | ok. 69% pasma | możliwe straty na zmianach wierszy SDRAM (kolor i Z w tym samym banku); położenie buforów wybiera sterownik |
| Odrzucenie przez Z | 413 Mpix/s × 2 B = 826 MB/s | ok. 78% pasma | j.w. |
| Clear koloru i Z | 1,23 MB w 1,421 ms = 865 MB/s | ok. 81% pasma | ZPLACE, 2D przez listę, D0.4 |
| Przygotowanie trójkąta | 0,46–0,68 µs, czyli 60–90 taktów | nie wiadomo | bardzo wolno; TNT2 ma kilka razy szybszy setup. Nie wiadomo, ile zależy od formatu wierzchołka i włączników ustawianych przez oryginał |
| Pobieranie listy | 174 MB/s z AGP 4× (ok. 16% magistrali) | kolejka AGP na maksimum | granica czytnika poleceń; nie sprawdzono list w pamięci karty |

### Szyna 128-bit i AGP: co da się zmienić

**Szyna 128-bit: sprawdzone na Tecrze (19–20.12.2026), bez zysku, temat zamknięty.**
GR B8 bit 4 i CR5D bit 0 to konfiguracja pamięci wpisywana przez VBIOS z bajtu 74h w ROM-ie
(poprawka 22.12.2026, [40](40-potoki-i-szyna.md); wcześniej uznaliśmy je za zworki na płycie). Sterownik bierze z nich bity
`InternalBusIs128` i `EnableDualPort` (G+0x5E bity 2 i 3), nadpisując wpis w rejestrze Windows,
i wpisuje 0x2126 = 0x01 (bit 1 = 128-bit). Próby (`BUS128.EXE`, `AGP128.EXE`, wyniki
w `work/results/d3d/`):

| Próba | Wynik | Pewność |
| --- | --- | --- |
| Wpis `tConfig\InternalBusIs128`="1" i restart | bez skutku: po starcie 0x2126 = 0x01 (zworka wygrywa) | pewne |
| 0x2126 bit 1 przy działającym sterowniku: wzorce w pamięci karty, kopia 2D | 0 błędów, także dla danych zapisanych przed przełączeniem; wypełnienie 876 MB/s i kopia 541 MB/s jak w 64-bit | pewne |
| To samo bez resetu AGP (CR3A bit 2), potem 3D | silnik 3D z list przestaje rysować (czarne klatki, natychmiastowy koniec), restart Windows nie pomaga, dopiero wyłączenie zasilania | pewne |
| Zmiana 0x2126 pod blokadą, przy bezczynnym silniku, z dwoma impulsami CR3A bit 2 („AGP Software Reset” w i1; robią to też `.drv` przy starcie i mini-VDD po wybudzeniu) | listy działają, pobieranie 23 ns na słowo jak w 64-bit, zapis rejestru z listy poprawny, 3D po powrocie sprawne | pewne |
| D3DBENCH w oknie w trybie 128-bit | czasy jak w 64-bit (w granicach szumu) | pewne |
| D3DBENCH w pełnym ekranie z podtrzymywaniem bitu przez program obok | zawieszenie (bit ustawiany ponownie w trakcie zmiany trybu, bez resetu AGP) | pewne |
| Flaga w pamięci sterownika (G+0x5E bit 2) ustawiona raz przez `BUS128 gflag` | `.drv` przy przejściu na pełny ekran przelicza ją ze zworki (G+0x5E e4 → e0, 0x2126 → 01), benchmark idzie w 64-bit | pewne |
| HAL `[new] bus128=1` (diagnoza): flaga, 0x2126 bit 1 i reset AGP po każdym `DriverInit` i przy `Flip`, gdy flaga zgaśnie, tylko przy bezczynnym układzie | tryb utrzymany przez cały D3DBENCH w pełnym ekranie (od 1,6 s do 16,1 s z 17 s), obraz rysowany; wszystkie 19 testów jak w 64-bit (clear 1840 µs, fill 11 162 µs, filltex 20 049 µs, tris 4287 µs), 3D sprawne po powrocie | pewne |

Dword 0x2124 to słowo komendy silnika 2D: bajt 0x2124 to komenda (`.drv` pisze tylko ten bajt),
a bity 16 i 17 (bajt 0x2126) oba HAL-e biorą z G+0x5E przy każdej komendzie Blt. Bit 17 to więc
tryb 128-bit. Nasz HAL czyta te bity teraz przy każdej komendzie, jak oryginał (wcześniej raz przy
starcie). `.drv` przelicza flagę ze zworki przy każdej zmianie trybu, także już po `DriverInit`.

Wynik: tryb utrzymany w pełnym ekranie nie zmienia żadnego czasu, także w testach ograniczonych
wypełnianiem (fill, filltex, big). Bit najpewniej przełącza wewnętrzną ścieżkę układu, a nie
zewnętrzną szynę, bo dane w pamięci karty zostają poprawne (prawdopodobne). Opcja `bus128`
zostaje w HAL-u jako diagnoza, domyślnie wyłączona. Wniosek dla sterownika: każda zmiana
0x2126 wymaga resetu AGP (CR3A bit 2).

**AGP po stronie mostka i protokołu: wszystko na maksimum.** 4× (najwyższy tryb AGP 2.0 i 815EM),
SBA włączone, kolejka 32 żądań. Fast Writes: bit 4 statusu AGP zgaszony i w 815EM, i w karcie,
więc żadna strona ich nie obsługuje. `EnableAGPAdjust` (GR A1/GR A2) wygląda na strojenie
elektryczne interfejsu (opóźnienia, impedancja): tego nie ruszamy, tak jak timingów.

**AGP i arbitraż po stronie układu: niewykorzystane pola.** Blok 0x2300–0x2370 w XP zgadza się
z kartą katalogową CyberBlade i1 (VIA VT8601A, rozdział „Graphics Accelerator AGP Registers”,
s. 61–64), co potwierdza użycie 0x234C, 0x2350, 0x2368 i 0x2370 w HAL-u. Odczyt z Tecry
(`work/results/tl/MMIO1.BIN`) i znaczenie pól według i1:

| Rejestr | Tecra | Pole według i1 | Co może dać | Pewność dla XP |
| --- | --- | --- | --- | --- |
| 0x236C bit 22 | 0 | Long Read Command Enable: długie żądania odczytu AGP (do 4 × długość) | szybsze pobieranie list (174 MB/s, 16% magistrali) | sprawdzone: bez zmiany (niżej) |
| 0x236C bit 23 | 0 | High Priority Command Enable | żądania list z wysokim priorytetem w mostku | sprawdzone: bez zmiany |
| 0x236C bity 19–21, 16–17 | 0 | priorytety kanałów 0–2 po stronie systemu i pamięci karty | kolejność kanałów (lista, tekstury AGP, kopie) | sprawdzone (20, 16–17): bez zmiany |
| 0x2364 | 0 | progi liczników arbitrażu kanałów | j.w. | do sprawdzenia |
| 0x2340/0x2344 | wartości przypadkowe | i1: lista komend w pamięci karty (start, rozmiar) | lista bez AGP, inne opóźnienie | wątpliwe: w XP kolejka w pamięci karty przeszła z 0x23B0 do 0x2F00, a odczyt wygląda na nieużywany rejestr |
| SR0D bity 7–4 | 6 | próg żądań kolejki obrazu (pusta o 24 poziomy) | rzadsze przerywanie silnika przez odświeżanie ekranu | prawdopodobne (VGA rozszerzone mogą się różnić) |
| CR1A–CR1C | 00 / 75 / 9D | liczniki „kill” arbitra: ile żądań przyjąć przed zmianą właściciela | dłuższe serie silnika, mniej zmian wierszy SDRAM | wątpliwe dla XP |
| CR62 bity 1–2 | 0 / 0 | polityka arbitrażu: stały priorytet albo karuzela | j.w. | wątpliwe dla XP |

**Pomiar pól AGP (20.12.2026, `AGPCTL.EXE`, `work/results/d3d/agpctl-2.txt`): bez zysku.** Zapis
0x236C przez MMIO z bitem 22, 23, oboma, bitem 20, bitami 16–17 i wszystkimi 16–23, przy pustym
ringu oryginału, a po każdym wariancie przywrócenie 0x10000000. We wszystkich wariantach odczyt
0x236C zostaje 0x10000000, zapis rejestru z listy dochodzi, a 256 K NOP-ów idzie 6113–6115 µs,
czyli 23,3 ns na słowo (171 MB/s), tak samo jak bez zmian. Pola albo nie istnieją w XP, albo są
tylko do zapisu i nic nie zmieniają (blok jest częściowo tylko do zapisu: HAL wpisuje do 0x2368
0xA0001, odczyt daje 0x20001). Pewne: te bity nie przyspieszają pobierania list. 23,3 ns to ok.
3,1 taktu przy 133 MHz na słowo; równy czas niezależnie od ustawień AGP sugeruje, że ogranicza
czytnik poleceń, nie AGP (prawdopodobne; rozstrzygnie D0.3, lista w pamięci karty). 0x2364 nie
ruszaliśmy: w i1 opisuje tylko kanał 2, którego listy nie używają.

**Arbitraż pamięci (20.12.2026, `ARBTEST.EXE`, `work/results/d3d/arbtest-1.txt`): nie ruszać.**
Znaczenie według i1: CR1A, CR1B, CR1C = liczniki „kill” arbitra kolejki obrazu, wysokiego
i niskiego priorytetu (ile żądań przyjąć przed oddaniem pamięci, 00 = bez limitu); CR62 bity 1
i 2 = polityka (stała albo karuzela). Na Tecrze 00, 75, 9D, 40. Pomiar silnikiem 2D (100 wypełnień
i 100 kopii 1024×512) przy każdym wariancie, po każdym przywrócenie:

| Wariant | Wypełnienie | Kopia | Uwagi |
| --- | ---: | ---: | --- |
| oryginał | 876 MB/s | 541 MB/s | |
| CR1C = 00 | 1498 MB/s | 584 MB/s | ponad limit szyny 64-bit przy 133 MHz (1064 MB/s); po przebiegu zepsuty obraz w pamięci karty |
| CR1B = 00, CR1C = 00 | 1396 MB/s | 590 MB/s | j.w. |
| CR1C = 20 | 1026 MB/s | 517 MB/s | kopia wolniejsza |
| CR1B = 00 | 884 MB/s | 546 MB/s | +1% |
| CR62 bit 1 (karuzela wysokiego) | 884 MB/s | 545 MB/s | +1% |
| CR62 bit 2, CR1A = 40 | bez zmian | bez zmian | |

Wypełnienie szybsze niż fizyczny limit szyny oznacza, że silnik nie zapisał wszystkiego albo
zgłosił koniec za wcześnie; po przebiegu obraz pulpitu był zepsuty (kolorowa kasza, odświeżenie
ekranu pomogło). Drugi przebieg ze sprawdzaniem zawartości zepsuł obraz tak, że trzeba było
zresetować Tecrę, a plik wyników został pusty. CR1C = 00 psuje dane w pamięci karty (pewne:
zepsuty obraz dwa razy, tylko przy tym ustawieniu). Pozostałe warianty dają najwyżej 1%. Temat
zamknięty: rejestrów arbitrażu nie zmieniamy. Uwaga: bloki SR50–SRBF i CR66–CRD7 różnią się między
uruchomieniami Windows także bez testów (`vgaregs-128boot.txt` wobec `vgaregs.txt`), więc ich
zmiana po teście nie świadczy o uszkodzeniu.

**VBIOS: CR1B–CR1D to najpewniej timingi pamięci, nie arbitraż (20.12.2026, `VIDEO.ROM`
z C000 po starcie, `work/results/rom37/`).** VBIOS 1.60 ustawia CR1B, CR1C i CR1D w tej samej
procedurze startowej, która programuje zegar pamięci (PLL w SR16/SR17). Obie wartości bierze
z tablic indeksowanych tym samym numerem częstotliwości; dla Tecry numer jest stały (3).
Częstotliwość policzona z PLL (14,318 MHz × (N+8) / ((M+2) · 2^K), N = SR16,
M = SR17 bity 0–5, K = SR17 bity 6–7):

| MCLK | SR16 SR17 | CR1B CR1C CR1D |
| ---: | --- | --- |
| 100 MHz | 30 80 | 65 9C 63 |
| 125 MHz | 3E 42 | 65 9C 63 |
| **133 MHz (Tecra)** | **D7 84** | **75 9D 63** |
| 143 MHz | 3E 05 | 75 9D 63 |
| 150 MHz | 22 40 | 75 9D 63 |
| 165 MHz | 26 40 | 85 A6 64 |
| 188 MHz | 54 05 | A5 A7 64 |
| 202 MHz | 5B 05 | A5 A7 64 |

Wartości odczytane na Tecrze (CR1B 75, CR1C 9D, CR1D 63, SR16/SR17 D7/84) zgadzają się
z wierszem 133 MHz (pewne). Trzy bajty rosną razem z zegarem pamięci i nie zależą od trybu
obrazu, a CR1A VBIOS zeruje osobno. Tak zachowują się parametry czasowe kontrolera SDRAM
(liczby taktów), nie liczniki arbitra. Opis z karty i1 (liczniki „kill”) w XP najpewniej nie
obowiązuje (prawdopodobne). To tłumaczy wynik CR1C = 00: pozorne wypełnienie ponad limit szyny
i zepsute dane wyglądają jak za krótkie timingi. Zmiana CR1B–CR1D to zmiana timingów SDRAM,
której zgodnie z zasadą projektu z 13.12.2026 nie robimy. Pierwszy przebieg ARBTEST zrobił to
nieświadomie; dalszych prób nie będzie.

**Nagłówki PCI karty i mostków (20.12.2026, `PCIHDR.EXE`, tylko odczyt,
`work/results/d3d/pcihdr.txt`).**

| Urządzenie | Rejestr | Wartość | Znaczenie |
| --- | --- | --- | --- |
| karta 01:00.0 | komenda / stan | 0007 / 0230 | I/O, pamięć i bus master włączone; 66 MHz, lista kapsuł |
| karta | latency timer (0x0D) | **0x08** | 8 taktów; liczy się tylko w transakcjach PCI (FRAME#), gdy mostek zabierze GNT# |
| karta | cache line size (0x0C) | **0x00** | nieustawiony: karta jako master PCI może używać tylko zwykłego Memory Read, nie Memory Read Line/Multiple |
| karta | AGP stan / komenda | 20000207 / 1F000304 | 1/2/4×, SBA; włączone 4×, SBA, 32 żądania |
| mostek AGP 00:01.0 | latency primary / secondary | 0x40 / 0x40 | |
| mostek AGP | okno pamięci, sterowanie | F7F00000–FDFFFFFF, 0x08 | VGA włączone |
| host 00:00.0 (82815) | AGP stan / komenda (kapsuła 0xA0) | 1F000207 / 00000304 | 4×, SBA |
| host | APBASE (0x10), rozmiar (0xB4) | F0000000, 0x30 | apertura 64 MB (APSIZE bit 3 = 0, pewne z karty katalogowej 82815EM) |

Jeśli układ pobiera listy potokowymi żądaniami AGP (SBA), latency timer i cache line size nie
mają znaczenia. Jeśli pobiera je zwykłymi odczytami PCI przez magistralę AGP, cache line size 0
ogranicza go do Memory Read, a 82815 może wtedy oddawać krótkie serie z pełnym opóźnieniem
pamięci na każdą; 171 MB/s (poniżej szczytu nawet AGP 1×, 266 MB/s) pasuje do takiego obrazu.

Pomiar (20.12.2026, `PCIW.EXE` + `AGPCTL.EXE`, `work/results/d3d/PCIA0..2.txt`, `pciw.txt`):
zapis cache line size 8 do karty nie trzyma się (odczyt 0), więc karta tego rejestru nie ma
i nie używa Memory Read Line/Multiple (pewne). Latency timer 0x40 przyjęty, a pobieranie listy
bez zmian: 23,3 ns na słowo przed, w trakcie i po (171 MB/s). Po teście karta ma znowu 0x08
(zrzut `pcihdr2.txt` zgodny z wyjściowym). Ustawienia magistrali po stronie PCI nie ograniczają
więc list; najbardziej prawdopodobną granicą zostaje czytnik poleceń układu (ok. 3 takty na
słowo).

**Chipset 82815EM i strona procesora (20.12.2026, karta katalogowa Intel 82815EM GMCH2-M,
`WCTEST.EXE`, `AGPCTL.EXE p`).** Wszystko, co dotyczy komunikacji karty z systemem, jest ustawione
poprawnie albo nie ma wpływu na wydajność:

| Rejestr / pomiar | Na Tecrze | Ocena |
| --- | --- | --- |
| AGP Fast Writes | brak | 82815EM ich nie obsługuje (karta katalogowa: „does not support the use of AGP Fast Writes”), karta też ma bit zgaszony; zapis procesora do karty idzie jako PCI (pewne) |
| GMCHCFG 0x50, APCONT 0x51 | 0x40, 0x06 | stały priorytet arbitra (zalecany), apertura włączona i zablokowana po konfiguracji |
| AGPCTRL 0xB0 | 0x80 | bufor przekładu adresów apertury (GTLB) włączony (zwykła praca) |
| AMTT 0xBC, LPTT 0xBD | 0x00, 0x00 | domyślne Intela: minimalny czas posiadania magistrali dla mastera PCI i dla żądań AGP niskiego priorytetu wyłączony |
| ATTBASE 0xB8 | 0x00000000 | dziwne przy działających listach z apertury (F2000000+); nie wyjaśnione, na działanie nie wpływa |
| zapis procesora do pamięci karty | 116 MB/s przy zapisie po 4, 8, 16 B i `movntps` | write-combining działa (pewne: milion zapisów pod ten sam adres 422 mln/s, jak w RAM-ie); paczka 32 B trwa ok. 275 ns, czyli ok. 18 taktów AGP zamiast 10–11 przy pełnym burście; granicą jest karta albo ścieżka zapisu procesor→AGP w 82815 (bez ustawień) |
| CR39 (interfejs magistrali karty) | 0x05 | oryginalny `.drv` gasi bit 1 (CR39 = CR39 & ~2 \| 5), Linux tridentfb ustawia \|= 6; próba 0x07 (`WCTEST b`): bit 1 to burst odczytu (odczyt MMX 6 → 9 MB/s), zapis bez zmian, dane bez błędów (pewne); bit 2 (burst zapisu) już włączony |
| MISCC 0x72 | 0x0000 | bez ograniczania przepustowości pamięci (power throttle wyłączony) |
| PCI retry karty (CR55 bity 6–7, CR62 bit 6) | włączone (CR55 0x9F, CR62 0x40) | **próba z wyłączonym (`WCTEST r`, 20.12.2026): zapis procesora do pamięci karty 116 → 191–198 MB/s (+65%), dane bez błędów, odczyt bez zmian (pewne).** To samo robi oryginalny `.drv` przy wartości `PCIRetryOff` = „1” w `tConfig` (G+0x62 bit 19, domyślnie 0; przy ustawianiu trybu CR55 &= 0x3F, przy powrocie z DOS-a CR62 &= 0xBF) |
| zapis procesora do pamięci list AGP | 588 MB/s (docs/09) | write-combining działa |
| okno prefetchable mostka AGP (PMBASE/PMLIMIT 0x24) | wyłączone (FFF0 / 0000); BAR0 karty FC000000 zgłoszony jako non-prefetchable | próba (`WCTEST w`, 20.12.2026, przy wyłączonym PCI retry): framebuffer FC000000–FDFFFFFF w oknie prefetchable, reszta F7F00000–FBFFFFFF w zwykłym; zapis 190–198 MB/s i odczyt 5–6 MB/s jak przed, dane bez błędów (pewne). 82815 nie łączy w tym oknie paczek 32 B w dłuższe serie; ok. 195 MB/s to granica paczek 32 B przy 266 MB/s zapisu PCI na AGP |
| odczyt procesora z pamięci karty | 5 MB/s słowami 4 B, 6 MB/s MMX 8 B | ok. 800 ns na odczyt; sterownik i ICD i tak ich unikają |
| odpytywanie stanu listy co 0, 1, 5, 20, 100 µs | 23,3 ns na słowo za każdym razem | odczyty MMIO procesora nie zabierają karcie magistrali (pewne); AMTT i LPTT nie mają tu czego poprawiać |

**`PCIRetryOff` = „1” na Tecrze (20.12.2026, `work/results/pciretry/`).** Po wpisie i restarcie
`.drv` sam ustawia CR55 = 0x1F i CR62 = 0x00 (sprawdzone VGAREGS). Wyniki przed → po:

| Test | Retry włączone | Retry wyłączone |
| --- | --- | --- |
| WCTEST, zapis procesora do pamięci karty | 116 MB/s | 191–197 MB/s, dane bez błędów |
| D3DBENCH (19 scen, pełny ekran) | | bez zmian w granicach 1–2% (`texlock` 8706 → 8626 µs, `texfree` 8658 → 8498 µs) |
| DDTEST | | bez zmian (wypełnianie 150 → 160 µs, jeden przebieg) |
| Quake 3 `demo001` 640×480, pełny ekran / okno | 51,1 / 48,4 fps | 51,1 / 48,5 fps |
| Quake 2 `q2demo1` 640×480 w oknie | 51,3–51,4 fps (wcześniejsze przebiegi) | 51,1–51,3 fps |
| GDISTRES 127 s z D3DBENCH ×9 | | bez zawieszenia, 0 złych pikseli (432 sprawdzone, reszta zasłonięta) |
| GDISTRES z Quake 3 w oknie | | bez zawieszenia, 0 złych pikseli ze 100 224; Quake 3 45,3 fps przy obciążeniu GDI |

Wniosek: gry i testy ograniczone przez układ nie zyskują, bo w trakcie rysowania procesor prawie
nie pisze do pamięci karty. Zysk dotyczy GDI (`.drv` rysuje programowo wprost do pamięci karty),
wczytywania tekstur, wideo i rysowania programowego w ICD. W testach stabilności (ok. 3 minuty pod
obciążeniem list i GDI) bez zawieszeń; dłuższe użytkowanie do sprawdzenia. Wyłączenie:
`regedit /s C:\TRIDTEST\PCIRON.REG` i restart.

Jedyne ustawienia, które mogłyby jeszcze coś zmienić, to AMTT i LPTT przy dużym ruchu procesora
do karty w tym samym czasie co pobieranie listy. Lista potrzebuje jednak 171 MB/s z 1066 MB/s
magistrali AGP 4×, a zapis procesora do karty to najwyżej ok. 195 MB/s, więc zapasu jest dużo;
nie testuję ich. Rejestrów pamięci RAM (DRAMT, PAM, BUFF_SC = siła buforów) nie ruszam.

Pola AGP są czystymi ustawieniami protokołu i kolejności żądań, nie zegarami ani timingami.
Najgorszy skutek błędnego ustawienia to zawieszenie układu, z którego wychodzi się restartem.
Pola arbitrażu pamięci przy złym ustawieniu mogą dać migotanie albo śmieci na ekranie (kolejka obrazu
nie nadąża); to też znika po restarcie, ale wymaga większej ostrożności.

## 3. Lista usprawnień według priorytetu

Priorytet = szansa na wyraźny wzrost FPS w pełnoekranowych grach D3D. Najpierw punkty, w których
sterownik może ograniczać układ; każdy zaczyna się pomiarem na własnych listach (bez kodu Tridenta),
który może go zamknąć.

### D0. Pomiary (warunek reszty, 2–3 dni)

0. **Pola AGP układu: zrobione, bez zysku** (punkt 2, `AGPCTL.EXE`). Pierwotny opis: Ta sama lista NOP-ów i zapisów rejestrów, mierzona w ns
   na słowo, z 0x236C bit 22 (długie odczyty), potem bit 23 (wysoki priorytet), potem progi 0x2364.
   Po każdym przebiegu przywrócić 0x10000000 i 0. Jeśli pobieranie przyspieszy, ten sam bit
   wpisuje nasz HAL przed startem list oryginału (D2) i ICD.
1. **Położenie Z względem koloru, wykonane 20.12.2026.** [ZPLACE](34-zplace.md)
   przy stałym pitch i odstępach od 0 do 4 MiB nie wykazał powtarzalnego zysku
   powyżej 5% dla zapisu, odrzucania, dwóch tekstur ani mieszania. D1 odkładamy.
2. **Koszt przygotowania trójkąta: zrobione** (20.12.2026, `TRICOST.EXE`,
   `work/results/d3d/tricost-2..5.txt`, cztery przebiegi zgodne co do kilku ns). Własne listy,
   cel 64×64, trójkąty 2×2 px, czas na trójkąt = (t(4000) − t(1000)) / 3000:

   | Wariant | Słowa na trójkąt | ns na trójkąt | Samo pobranie słów |
   | --- | ---: | ---: | ---: |
   | x y z rhw kolor, trzy nowe wierzchołki (jak oryginał dla trójkątów bez tekstury) | 16 | 372 | 372 |
   | to samo + kolor zwierciadlany | 19 | 442 | 442 |
   | to samo + u0 v0 (jak jedna tekstura) | 22 | 512 | 512 |
   | x y z kolor, trzy nowe | 13 | 345–349 | 302 |
   | wachlarz, jeden nowy wierzchołek (5–6 słów) | 5–6 | 345 | 116–139 |
   | wachlarz odrzucony przez culling w układzie | 5 | 119 | 116 |
   | 16 słów, odrzucony przez culling / 0 px / 8 px / płaskie | 16 | 372 | 372 |
   | 16 słów z testem i zapisem Z | 16 | 392–399 | 372 |

   Wnioski (pewne dla tych list):
   - **Narysowany trójkąt kosztuje co najmniej ok. 345 ns** (ok. 46 taktów przy 133 MHz, najwyżej
     ok. 2,9 mln trójkątów na sekundę), niezależnie od formatu, cieniowania i wielkości do 8 px.
   - **Powyżej ok. 15 słów decyduje pobieranie listy:** 23,3 ns na słowo. Format oryginału bez
     tekstury (16 słów) jest więc tylko 8% nad podłogą, z jedną teksturą (22 słowa) 48%, z dwiema
     teksturami (28 słów, 652 ns) prawie dwa razy.
   - **Trójkąt odrzucony cullingiem w układzie kosztuje tylko pobranie swoich słów** (119 ns przy
     5 słowach, 372 ns przy 16): układ pomija przygotowanie, ale słowa i tak musi pobrać. Culling na
     CPU oszczędza całe pobranie.
   - Trójkąt 0 px kosztuje tyle samo co 2 px: wczesnego odrzucenia pustych trójkątów nie ma.
   - Format bez rhw i bez koloru (tylko x, y, z) zatrzymuje czytnik list (zawieszenie do restartu).
   - W D3DBENCH mały trójkąt w oryginale kosztował 0,46–0,68 µs, a tu z Z 0,39–0,40 µs; różnicę
     dokłada ścieżka oryginału (do sprawdzenia w zapisie jego list).

   Co z tego wynika dla D2: przy trójkątach z teksturą wysyłanych jako trzy nowe wierzchołki
   krótszy zapis (wierzchołki dzielone przez gniazda, culling na CPU zamiast w układzie) skraca
   czas układu na trójkąt o ok. 1/3 dla narysowanych i całkowicie dla odrzuconych. Zysk w FPS
   zależy od tego, ile czasu klatki gra spędza na przygotowaniu trójkątów, a nie na wypełnianiu.
3. **Lista w pamięci karty: zrobione, w XP niedostępna** (20.12.2026, `LISTFB.EXE`,
   `work/results/d3d/listfb-*.txt`). Kanał 0 z i1 („FB Command List”, 0x2340 początek, 0x2344
   rozmiar, 0x2368 bit 0 włączenie, 0x2370 bit 0 zajętość) nie istnieje albo działa inaczej:
   0x2340 i 0x2344 przyjmują wszystkie 32 bity (w i1 bity 31–19 „zawsze 0”, więc to raczej zwykła
   pamięć), a lista w powierzchni w pamięci karty (zapis 0x2130 i NOP-y, początek w bajtach albo
   w słowach 8 B) nie wykonuje się ani po zapisie rozmiaru, ani po włączeniu kanału 0; bit
   zajętości się nie zapala. Lista z AGP działa normalnie po próbie (pewne). Żaden sterownik
   Tridenta tych rejestrów nie używa. Drugi tryb uruchamiania list z oryginału
   (0x2368 = 0xA0000) daje te same 23,3 ns na słowo (`agpctl-3.txt`). Rozstrzygnięcia „czytnik
   czy AGP” nie ma, ale wniosek praktyczny jest ten sam w obu przypadkach: ścieżki z pominięciem
   AGP nie ma, więc liczy się liczba słów listy na trójkąt (D2).
4. **Clear, wykonane 20.12.2026.** [ZPLACE](34-zplace.md) potwierdza, że 2D przy 16 bpp
   jest szybsze od czworokąta 3D. Pakowanie par pikseli do 32 bitów nic nie daje.
   W zapisie D3DBENCH oryginał już używa 2D.
5. **Zapis list oryginału w 3DMark 2000: zrobione** (20.12.2026, `[hal] capture=100`,
   `MARKTICK.EXE 10` = znacznik co 10 s, 41 znaczników, wynik 1667 pkt w czasie zapisu,
   `work/results/d3d/cap3dm.bin`, `python3 -I tools/tecra/tristat.py`). Z każdego okna 10 s
   zapisane pierwsze 100 KB list (58 300 trójkątów), cały przebieg to 758 MB list w 406 s.

   | Testy (znaczniki) | Słowa na trójkąt | Trzy nowe / jeden nowy wierzchołek | Tempo list na początku okna |
   | --- | ---: | --- | ---: |
   | gry, Helicopter i Adventure (2–25, 40–41) | 16–25 (12 w 9) | głównie trzy nowe | 0,45–0,75 mln słów/s |
   | wypełnianie i tekstury (28–32, 36–39) | 8–11 | prawie same paski | 0,01–0,05 mln słów/s |
   | ekrany między testami (26–27, 33–35) | 15–16 | pół na pół, 20–67% słów to stan | – |

   Formaty: 7 słów na wierzchołek w większości testów, 8–10 w części testów gier, 5 w jednym.
   Komenda z bitem cullingu w układzie w 0–36% trójkątów (70% w jednym oknie), druga tekstura
   w 0–99% zależnie od testu.

   Wniosek (prawdopodobny, z tempa list): w testach gier układ dostaje ok. 0,5–0,75 mln słów
   na sekundę, czyli 30–45 tys. trójkątów na sekundę. Z modelu z D0.2 to ok. 1,5% czasu
   układu na pobieranie list i ok. 2% na przygotowanie trójkątów. Cały zapis daje 1,9 MB/s
   list, ok. 1% czasu układu. Model z D0.2 liczy dla zapisanych trójkątów 25,7 ms wobec 20,1 ms
   przy samej podłodze 345 ns, więc nawet trójkąt skrócony do podłogi oszczędza ok. 22% z tych
   2–3%. **W 3DMark 2000 przygotowanie i pobieranie trójkątów nie ograniczają wyniku**: czas
   układu idzie na wypełnianie (Z, tekstury, mieszanie, Clear), albo układ czeka na CPU
   (wierzchołki liczy procesor). Wcześniejszy szacunek D2 (6–10 ms na klatkę) był za wysoki
   o rząd wielkości. Zostaje rozdzielenie CPU i wypełniania (niżej).

   **Sprostowanie (27.12.2026):** dla Helicopter High ten wniosek jest za niski. Zapis obejmował tylko
   początek każdego okna 10 s. W odtworzonej całej klatce pobieranie listy i przygotowanie trójkątów
   to ok. 14% czasu układu ([48](48-plan-helicopter.md) p. 2).

   Pierwotny plan punktu: **3DMark w rozbiciu.** Tryb wsadowy (`/batchrun`) albo okno szczegółów przez `LOGWAIT -dump`:
   wyniki testów osobno, dwa przebiegi; `[hal] capture` (pierścień) w czasie testów: słowa
   na trójkąt, formaty wierzchołka, Clear, stany. Do tego przełączniki diagnostyczne w pośredniku
   (bez Z, bez tekstur, bez mieszania, viewport 1×1), żeby rozdzielić czas na wypełnianie, Z,
   tekstury i geometrię.

### D1. Położenie buforów (odłożone po D0.1)

Przy 1024×768 dodatkowe 4 MiB dały medianę zysku 3,4% w zapisie Z, 1,4% z dwiema
teksturami i 1,7% przy mieszaniu. Koszt w VRAM i rozrzut nie uzasadniają zmiany alokatora.

### D2. Krótszy i tańszy trójkąt (P3 po D0.5: w 3DMark 2000 bez znaczenia)

- Własna emisja trójkątów dla zamkniętych partii D3DTLVERTEX (część N3 z docs/06): najkrótszy
  format wierzchołka dla stanu, bez zbędnych włączników z D0.2, ponowne użycie wierzchołków
  w paskach i listach indeksowanych (16 → 6–7 słów), pomijanie powtórzonej komendy (docs/30).
  Kod emisji istnieje w ICD (`gl/hwtri.c`). Reszta DP2 zostaje w oryginale.
- Jeśli D0.3 pokaże szybsze pobieranie z VRAM: bufory list w pamięci karty dla scen z dużą liczbą
  trójkątów.
- Zysk: według D0.5 w 3DMark 2000 najwyżej ok. 0,5% czasu układu (trójkąty to 2–3% czasu
  układu, skrócenie do podłogi 345 ns oszczędza z tego ok. 22%). Opłaca się tylko w grach z dużo
  większą liczbą trójkątów na sekundę; bez takiego przypadku D2 spada do P3. Ryzyko średnie
  (stan kontekstu oryginału).

### D3. Test alfa przy mieszaniu przezroczystości (P1, bez zmiany obrazu)

- Przy mieszaniu SRCALPHA/INVSRCALPHA albo SRCALPHA/ONE bez testu alfa dopisać test alfa > 0:
  fragment z alfą 0 nic nie zmienia, a układ nie czyta wtedy i nie zapisuje celu. W ICD
  (`alphazero`) dało to w Quake 3 +1,6% i mniej długich klatek.
- Realizacja w pośredniku: stany dopisane do DP2 albo poprawka rejestrów cieniowych kontekstu.

### D4. Clear (zamknięte dla RGB565 i Z16 po D0.4)

Pozostawić wypełnienie 2D. Wcześniejsza prognoza 4,7 ms wynikała z przeskalowania
czasu całej pustej klatki. Samo czyszczenie w 1024×768 zajęło 3,627 ms.

### D5. Opcje zmieniające obraz (P2, domyślnie wyłączone, zakładka „3D Driver”)

| Opcja | Mechanizm | Spodziewany efekt |
| --- | --- | --- |
| Tekstury 16-bitowe | nie zgłaszać formatów 8888 (`TextureFormatCnt`) | połowa pasma tekstur w grach z 32-bitowymi |
| Filtr dwuliniowy zamiast trójliniowego | `MIPFILTER_LINEAR` → `POINT` | szybsze próbkowanie |
| Przesunięcie LOD +0,5 | dopisanie do LODBIAS | mniej pasma tekstur, lekko rozmyty obraz |
| Z 16-bitowy | nie zgłaszać Z24/32 | połowa pasma Z |
| Kompresja tekstur DXT przy wgrywaniu | zamiana RGB565/4444 na DXT1/3 (układ obsługuje DXT, docs/08) | 4–8× mniej pasma tekstur, straty jakości |

### D6. D3D w oknie bez opróżniania potoku (P2, tylko okno)

- E1 (`[new] e1=1`): test `vb` w oknie 9,7 → 6,7 ms. Brakuje testu przełączania na DOS,
  zmiany trybu i wielu kontekstów (docs/06). Zysk 30–45% w oknie, zero w pełnym ekranie.

### D7. Tekstury w AGP (P3)

- Oryginał zgłasza 15 MB lokalnie i 20 MB w AGP (`AGPTexSys=1`). DirectDraw kładzie tekstury
  najpierw w pamięci karty, do AGP trafiają po jej zapełnieniu albo na żądanie aplikacji
  (`DDSCAPS_NONLOCALVIDMEM`).
- **Pomiar 20.12.2026** (`D3DBENCH a`, pełny ekran 640×480, `PCIRetryOff` = „1”, logi w
  `work/results/agptex/`; nowa scena 20 `upload`: jak `texfree`, ale procesor zapisuje 8 razy
  całą teksturę 256×256, czyli 1 MB na klatkę):

| Test | pamięć karty | AGP |
| --- | ---: | ---: |
| 20 upload, 1 MB zapisu procesora do tekstury na klatkę | 16,6 ms | 23,9–24,1 ms |
| 12 tex1, pomniejszanie bez mipmap | 10,0 ms | 8,4 ms (w jednym z dwóch przebiegów 10,0 ms) |
| 3 filltex, 8 ekranów, powiększanie | 20,0 ms | 20,8 ms (13.12: 20,0 ms) |
| 19 mip | 3,34 ms | 3,34 ms |
| 18 nolock, prostokąt z teksturą i 2000 trójkątów | 8,3 ms | 6,7 ms |

  Próbkowanie z AGP nie jest wolniejsze, a przy pomniejszaniu bez mipmap bywa szybsze. Wolniejsze
  jest wczytywanie tekstur procesorem.
- **Sterta tekstur AGP jest niebuforowana** (pewne, WCTEST tryb `a`). DirectDraw ma stertę AGP
  F0C00000–F1FFFFFF (liniowo D121E000–D261DFFF, flagi 0x19 z ISWC, 20 MB zatwierdzone). We
  wszystkich 160 teksturach 256×256 zapis słowami 4 B idzie 65 MB/s (8–16 B: 132 MB/s), a pod ten
  sam adres 16 mln zapisów na sekundę; przy łączeniu zapisów byłoby kilkaset milionów. Bufory list
  HAL-a w tej samej aperturze (F2000000–F2BFFFFF) mają łączenie zapisów: 588 MB/s (docs/09).
  Dla porównania zapis do pamięci karty to ok. 195 MB/s.
- **Przyczyna: MTRR (pewne, odczyt 20.12.2026).** Odczyt przez własny VxD `TRIDMSR.VXD`
  (tylko odczyt, program `MTRRRD.EXE`, wynik w `work/results/agptex/mtrrrd.txt`):

| MTRR | Zakres | Typ |
| --- | --- | --- |
| 0 | 00000000–07FFFFFF (128 MB RAM) | WB |
| 1 | F0000000–F1FFFFFF (dolna połowa apertury AGP) | **UC** |
| 2 | F2000000–F3FFFFFF (górna połowa apertury AGP) | WC |
| 3 | FC000000–FCFFFFFF (pamięć karty, BAR0) | WC |
| 4 | FEEA0000–FEEBFFFF | WB |
| 5 | FFF00000–FFFFFFFF (BIOS) | WP |
| 6, 7 | wolne | |

  Typ domyślny UC. PAT nie jest domyślny: wpisy 0–3 (i tak samo 4–7) to WB, **WC**, UC-, UC
  (domyślnie wpis 1 to WT), więc ktoś w systemie przeprogramował PAT i strona z PWT 1, PCD 0 byłaby
  WC niezależnie od MTRR (nie ustaliłem kto). Strony sterty tekstur
  i buforów list mają ten sam wpis PAT (PCD 1, PWT 0, czyli UC-), więc typ wynika z MTRR: sterta
  w MTRR1 jest UC, bufory list w MTRR2 są WC, pamięć karty w MTRR3 jest WC. `vgartd.vxd` w kodzie
  ustawia WC na dolną połowę apertury i z niej daje rezerwacje z flagą WC (tak DirectDraw rezerwuje
  stertę z ISWC). Stan na Tecrze jest odwrotny i nie ustaliłem, kto go tak ustawił (BIOS, menedżer
  MTRR Windows albo inny sterownik).
- **Próba MTRR1 = WC (20.12.2026, pewne z pomiaru).** `TRIDMSR.VXD` dostał kod 2: zmianę typu
  jednego zmiennego MTRR według procedury Intela (CLI, CR0.CD, WBINVD, CR3, MTRRdefType.E = 0 na
  czas zapisu), tylko przy dokładnie oczekiwanej bazie, masce i typie; `MTRRRD wc` / `MTRRRD uc`.
  Z MTRR1 typu WC:

| Pomiar | MTRR1 UC | MTRR1 WC |
| --- | ---: | ---: |
| WCTEST `a`, zapis słowami 4 B do 160 tekstur AGP | 65 MB/s | 543 MB/s |
| WCTEST `a`, zapisy pod ten sam adres | 16 mln/s | 413 mln/s |
| D3DBENCH `a`, 20 upload (1 MB tekstur na klatkę) | 24,1 ms | 10,0 ms |
| D3DBENCH `a`, 3 filltex | 20,8 ms | 20,0 ms |
| D3DBENCH `a`, pozostałe 18 scen | | bez zmian (±1%) |

  Wczytanie 1 MB do tekstury w AGP kosztuje więc ok. 1,7 ms zamiast 15,7 ms, mniej niż do pamięci
  karty (8,2 ms przy ok. 195 MB/s). Po próbie MTRR1 wrócił do UC; MTRR, PAT i CR0 zgodne z odczytem
  sprzed próby. Obraz i stabilność przy dłuższej pracy z WC nie są sprawdzone.
- **Co dałoby stałe włączenie:** szybsze wczytywanie tekstur tylko w grach, które trzymają tekstury
  w AGP (po zapełnieniu ok. 15 MB w karcie): ładowanie poziomów i doczytywanie w trakcie gry, nie FPS
  w stałej scenie. Możliwa droga: HAL ładuje `TRIDMSR.VXD` przy `DriverInit` i zmienia MTRR1, gdy ma
  dokładnie obecny układ. Ryzyko: nie wiadomo, czy coś w F0000000–F0BFFFFF (12 MB poniżej sterty)
  wymaga UC. To nie jest zmiana taktowania ani timingów. ICD trzyma tekstury w pamięci karty
  (docs/09), więc OpenGL tego nie dotyczy.
- **Opcja `[new] agpwc`** (20.12.2026, domyślnie 0, docs/29): HAL przy każdym `DriverInit` w trybie
  `new` ładuje `TRIDMSR.VXD` z `C:\WINDOWS\SYSTEM`, czyta MTRR1 i zmienia typ na WC tylko przy bazie
  F0000000, masce FE000800 i typie UC albo WC; inny układ zostawia bez zmian. Wynik w
  `C:\TRIDHAL.LOG`. Pole „AGP textures WC” na zakładce „3D Driver”. Wyłączenie: `agpwc=0` i restart
  Windows. Sprawdzone na Tecrze 20.12.2026: po restarcie pierwszy `DriverInit` (z MTRRRD) dał
  `agpwc 1, MTRR1 base f0000001`, MTRRRD pokazuje MTRR1 WC, D3DBENCH `a` `upload` 24,1 → 9,7 ms,
  pozostałe 19 scen w granicach 3 % (`filltex` 20,8 → 20,1 ms); logi w `work/results/agptex/`.
  3DMark 2000 z `agpwc=1` i `PCIRetryOff` (20.12.2026): 1668 pkt, tyle co przed obiema zmianami;
  w logu HAL-a `agpwc 2` (MTRR1 już WC) przy kolejnych `DriverInit`. Wczytywanie tekstur nie
  ogranicza wyniku 3DMark (`work/results/3dm/agpwc1.txt`).

### D8. CPU w `DrawPrimitives2` i badania (P3)

- 0,19 µs na trójkąt w oryginale, 4–12% czasu w 3DMark: przy grach czekających na układ nie da FPS.
- Ścieżka C (wierzchołki pobierane przez układ) była wolniejsza i zawieszała układ; T&L bez dowodu
  w rev. 63 (docs/12, docs/17).

### D9. Need for Speed III: na co idzie czas klatki i co z tym zrobić (25.12.2026)

Gra używa Direct3D 5 (`drivers\dx5\dx5a.dll`), 1024×768, ustawienia grafiki użytkownika bez zmian. Pomiar w wyścigu
(`tools/tecra/nfs3/d3dprof.py`), a potem nagrane klatki odtworzone na Tecrze w wariantach (`mkframe.py`, `FRAMEBENCH.EXE`
pod strażnikiem). Odtworzona klatka trwa 35,2 ms, w grze zmierzono 35,6 ms, więc warianty dobrze oddają grę.

**Granicą jest układ (pewne).** Jest zajęty przez 99,3–99,8% czasu. Procesor potrzebuje 8–12 ms na klatkę, resztę czeka w `Flip`.

| Przebieg | Klatka średnio | 95% klatek poniżej | Najdłuższa | Czekanie w `Flip` |
| --- | --- | --- | --- | --- |
| 16 bpp, jazda, 8 s | 34,7 ms (28,8 fps) | 43,9 ms | 48,6 ms | 78% |
| 32 bpp, 45 s | 64,4 ms (15,5 fps) | 78,1 ms | 87,6 ms | 82% |

„Ścinki co kilka sekund” to nie pojedyncze długie klatki, tylko 2–3-sekundowe spadki do 12–13 fps w 32 bpp. Rośnie wtedy prawie
wyłącznie czas układu (pewne). W nagraniach z jazdy klatka rośnie z 2,2 do 2,8 ekranu pikseli i z 1,7 do 2,9 tys. trójkątów, gdy na
ekranie jest więcej obiektów; że to ta sama przyczyna co w przebiegu 32 bpp, jest prawdopodobne.

**Gra sama wraca do 32 bpp.** Tryb 16 bpp wybrany w menu działa do wyjścia z gry; po następnym uruchomieniu w `config.dat`
(0x16AC) znów jest 32. Przyczyna nieustalona.

**Podział czasu układu** (ms; z różnic między wariantami, więc przybliżony):

| Część klatki | zwykła, 16 bpp | ciężka, 16 bpp | start wyścigu, 32 bpp |
| --- | --- | --- | --- |
| Clear koloru | 1,7 | 1,8 | 3,6 |
| Clear Z | 3,6 | 3,6 | 3,5 |
| Geometria i stan | 1,4 | 1,1 | 2,5 |
| Warstwy bez Z: niebo i ziemia, chmury, wskaźniki | 10,0 | 10,1 | 17,6 |
| Samochody (dwa przebiegi) | 3,5 | 2,3 | 4,5 |
| Droga i otoczenie | 15 | 26 | 29 |
| **Razem** | **35,2** | **44,6** | **60,6** |

**Skąd straty (pewne, z list komend):**

- **Bufor Z ma 32 bity także przy kolorze 16 bpp** (0x2C28 = `0x…23000`: pitch 4096, format 2). Sterownik zgłasza
  `dwDeviceZBufferBitDepth` = 0x500 (16 i 32), a gra bierze najgłębszy, nie patrząc na głębię koloru.
- **Mieszanie alfa jest włączone prawie dla wszystkiego**, także dla nieprzezroczystych powierzchni (0x2C04 = `0x029C85C2`), więc
  układ niepotrzebnie czyta cel. Ok. 1,5–1,7 ekranu z 2,4–3,0 ma alfę wierzchołków 255.
- Kolejka oryginału jest przy takim obciążeniu pełna: układ rysuje jedną klatkę, a trzy czekają. Od ruchu kierownicą do obrazu mija więc ok. 5 czasów
  klatki: ok. 180 ms w 16 bpp i 300 ms w 32 bpp (z długości kolejki zmierzonej w [44](44-plan-nfs3-d3d.md), samo opóźnienie niezmierzone).

**Zmierzony zysk** (ms układu na klatkę, najlepszy z trzech przebiegów):

| Wariant | zwykła, 16 bpp | ciężka, 16 bpp | start wyścigu, 32 bpp |
| --- | --- | --- | --- |
| dziś | 35,2 | 44,6 | 60,6 |
| Z16 | 28,8 | 35,6 | 52,0 |
| Z16, niebo i ziemia bez mieszania | 27,0 | 33,8 | 47,6 |
| Z16, wszystko z alfą 255 bez mieszania | 23,2 | 28,3 | 40,7 |
| jw. i mipmapy | 22,1 | 26,6 | 39,5 |
| jw. i bez Clear koloru | 20,4 | 24,9 | 35,9 |

Czwarty wiersz to górna granica: zakłada, że tekstury przy alfie 255 nie mają przezroczystych miejsc. Treści tekstur w zapisie nie
ma, więc udział drzew, płotów i podobnych jest nieznany.

**Plan wdrożenia**, z analizą kodu oryginału, opisem zmian, ryzykiem i sposobem sprawdzania: [44](44-plan-nfs3-d3d.md).

## 4. Kolejność

1. D0.0 (pola AGP), D0.1–D0.4 (własne listy, ok. 1–2 dni) i D0.5 (3DMark w rozbiciu).
2. D1 i D2 według wyników D0, potem D3.
3. D4–D6 jako kolejne kroki; D5 jako opcje dla użytkownika.

Kryteria: 3DMark 2000 Pro wsadowo (dwa przebiegi, wynik i testy osobno), D3DBENCH i zrzuty
`shots-orig` bez różnic dla punktów bez zmiany obrazu, pętla stabilności z GDI i przełączaniem
na DOS. Cel: poziom TNT2 M64 w 3DMark (ok. 1900–2000 pkt, +15–20%).
