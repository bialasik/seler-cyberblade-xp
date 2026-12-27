# Rejestry silnika 3D CyberBlade XP (etap G1)

Opis rejestrów stanu silnika 3D potrzebnych do rysowania w ICD OpenGL (`docs/07`, etap G4). Źródło:
przemiatanie stanów Direct3D 7 programem `STATESWP.EXE` z zapisem list komend oryginalnego HAL-a
(13.12.2026, 385 eksperymentów, wszystkie bez błędu). Kod oryginału posłużył tylko do ustalenia
formatu pakietu wielorejestrowego. Wszystko niżej opisuje zachowanie sprzętu własnymi słowami.

**Pewność.** „Pewne” znaczy: tak koduje ten stan oryginał, co widać wprost w zapisie list. Czy układ
rozumie pole tak, jak sugeruje nazwa stanu D3D, sprawdzą dopiero obrazy z naszego ICD w etapie G4.
Gdzie wniosek wykracza poza sam zapis, jest oznaczony jako prawdopodobny albo do sprawdzenia.

## Metoda

- `tools/tecra/bench/stateswp.c` tworzy w oknie urządzenie D3D7 HAL z celem 256×256 (565), buforem
  Z 16 bit i teksturą 256×256 565 z 9 poziomami mipmap. Każdy eksperyment dostaje własny znacznik
  (1000 + numer): ustawienie jednego stanu, trójkąt, przywrócenie wartości wyjściowej, trójkąt, Lock.
- Zapis list (`[hal] capture=4`, `CAPDUMP.EXE`) daje słowa, które oryginał wysłał dla każdego
  znacznika. `tools/tecra/g1map.py` śledzi wartości rejestrów przez cały zapis i dla każdego
  eksperymentu pokazuje zapisy przed pierwszym trójkątem (kodowanie wartości) i przed drugim (powrót).
- Grupy: stany renderowania (Z, alfa, mieszanie, culling, mgła, szablon, Z-bias), stany jednostek
  0 i 1 (operacje i argumenty kombinera, adresowanie, filtry, mipmapy), wszystkie formaty tekstur
  zgłaszane przez HAL, rozmiary od 1×1 do 2048×2048.
- Uruchomienie: `tecractl.py hal-new --capture 4`, restart, `CAPDUMP - r`, `STATESWP`,
  `CAPDUMP C:\TRIDTEST\CAPG1.BIN`, potem `g1map.py CAPG1.BIN STATESWP.TXT` (`--by-reg`,
  `--mark N`).

W oknie oryginał po każdym opróżnieniu wysyła od nowa cały stan (ok. 50 rejestrów), więc każdy
znacznik zaczyna się pełnym kompletem. Zmienione wartości widać jako różnice względem poprzednich.

## Pakiet zapisu kilku rejestrów (0x7F9x, 0x7FAx)

| Bity | Znaczenie |
| --- | --- |
| 31–22 | 0x1FE (`0x7F8…`), jak w zapisie jednego rejestru |
| 21–20 | liczba rejestrów − 1 (1 albo 2; 0 to zwykły `0x7F88`, 3 to seria `0x7FB0`) |
| 19–10 | indeks pierwszego rejestru: (rejestr − 0x2000)/4 |
| 9–5 | przy trzech rejestrach: młodsze 5 bitów indeksu środkowego; przy dwóch powtórzone starsze bity |
| 4–0 | młodsze 5 bitów indeksu ostatniego |

Wszystkie rejestry pakietu leżą w jednym bloku 32 rejestrów (wspólne bity 9–5 indeksu). Słowa danych
idą w kolejności rejestrów. Przykłady: `0x7F9C1305` = 0x2C10, 0x2C14; `0x7F9C270A` = 0x2C24, 0x2C28;
`0x7FAC31AE` = 0x2C30, 0x2C34, 0x2C38; `0x7F9C8321` = 0x2C80, 0x2C84 (prawdopodobne: zgodne
z polami cienia, z których oryginał bierze dane, i z wartościami w zapisie). Dekoder: `capdec.py`
(`multi_regs`, `writes`).

## Wierzchołek i komenda trójkąta

**Format wierzchołka (0x2818, słowo `0xFF80_0000 | v` z v parzystym), pewne:**

| Bity v | Znaczenie |
| --- | --- |
| 15 | z (float) |
| 14 | rhw (float) |
| 13 | kolor rozproszony (ARGB 8888, jedno słowo) |
| 12 | kolor zwierciadlany (ARGB 8888, alfa = współczynnik mgły); oryginał włącza go dla specular i dla mgły |
| 11–10 | u0, v0 (dwa floaty) |
| 9–8 | u1, v1 (dwa floaty, druga jednostka) |
| 7–0 | rodzaj prymitywu: 0x20 trójkąty, 0x10 linie (siatka), 0x00 punkty |
| 22, 17–16 | stałe 1, 1, 1 we wszystkich przebiegach (0x43 w bitach 16–22) |

Wierzchołek to x, y (floaty w pikselach celu), potem słowa w kolejności z, rhw, kolor, specular, u0,
v0, u1, v1, tylko dla zapalonych bitów. Oryginał przepisuje wartości D3D bez przeliczania (te same
floaty i ten sam ARGB). Przykład: trójkąt z kolorem i jedną teksturą to 1 + 3 × 7 słów.

**Komenda trójkąta (0x281C, słowo `0xFF80_0000 | v` z v nieparzystym):**

| Bity v | Znaczenie | Pewność |
| --- | --- | --- |
| 0 | komenda rysowania | pewne |
| 4 | druga jednostka tekstur włączona | pewne |
| 7 / 5 | cieniowanie Gourauda (0x80) / płaskie (0x20) | pewne (kodowanie), do sprawdzenia, który wierzchołek daje kolor |
| 15–9 | gniazda wierzchołków (niżej): 0x8000 trzy nowe, 0x7000, 0x3800 i 0x4600 jeden nowy | pewne (G5, obrazy) |
| 16 | culling w układzie (razem z 0x2C04 bit 27) | pewne (kodowanie) |
| 22, 21, 19 | stałe 1 | pewne |

**Gniazda wierzchołków.** Układ pamięta trzy ostatnie wierzchołki w gniazdach S0, S1, S2 i rysuje
trójkąt (S0, S1, S2). Bity 9–15 komendy mówią, jak je zmienić przed rysowaniem; za komendą idzie
tyle wierzchołków, ile jest nowych:

| Bity 9–15 | Zmiana gniazd | Trójkąt | Typowo |
| --- | --- | --- | --- |
| 0x8000 | S0, S1, S2 = trzy nowe | (nowy, nowy, nowy) | pierwszy trójkąt |
| 0x7000 | S0 = S2, S2 = nowy | (S2, S1, nowy) | pasek (co drugi trójkąt) |
| 0x3800 | S1 = S2, S2 = nowy | (S0, S2, nowy) | wachlarz, pasek, czworokąt 0-1-2 / 0-2-3 |
| 0x4600 | S0 = S1, S1 = nowy | (S1, nowy, S2) | drugi trójkąt czworokąta 0-1-3 / 1-2-3 |

Ustalone z kodu ścieżki B oryginału (porównanie indeksów z poprzednim trójkątem) i sprawdzone w ICD:
`GLBENCH` z tym kodowaniem daje obrazy identyczne co do piksela, Quake 3 różni się od wysyłania
pełnych trójkątów tyle samo co dwa przebiegi bez zmiany (losowe efekty gry).
[KS](30-tnl-pamiec-komendy-i-odrzucanie.md) potwierdził zachowanie komendy
i gniazda S2 między listami po synchronizacji F5 i zapisach stanu celu.
Nie badano wszystkich zmian stanu ani przejęcia silnika przez inny kontekst.

**Operacje 2D przed trójkątem (pewne, 23.12.2026).** Pierwszy trójkąt po kopii albo wypełnieniu układ wstrzymuje do
końca pracy silnika 2D, ale zapisy rejestrów za tym trójkątem wykonuje od razu. Trójkąt dostaje wtedy cudzy stan, a
włączenie bitu 7 rejestru 0x2D00 (druga jednostka tekstur) zatrzymuje układ, bo wierzchołki nie mają dla niej
współrzędnych. Wyłączenie i zmiana bez zmiany liczby tekstur psują tylko obraz ([07](07-opengl.md)). Drugi trójkąt czeka już na pierwszy, więc po operacjach 2D wystarczy
najpierw wysłać trójkąt poza oknem obcinania z tym samym stanem ([43](43-plan-glide.md)). Operacja 2D sama czeka na
wcześniejsze trójkąty z tej samej listy, ale prosto za trójkątem układ potrafi na niej stanąć, gdy procesor pisze w tym
czasie do pamięci karty. Pomaga tylko taki sam trójkąt poza oknem przed operacją albo koniec listy, puste słowa nie.

**Pamięć podręczna tekstur (pewne, 24.12.2026).** Kopia 2D do tekstury jej nie czyści: trójkąt narysowany potem bez zapisu
rejestrów tekstury czyta starą treść (`GLTEXCP same`: 6304 takie trójkąty i wszystkie złe). Czyści ją zapis bloku rejestrów
tekstur, także tymi samymi wartościami i także wtedy, gdy kopia jeszcze czeka na silnik 2D (0 złych z 28 800). Nie
sprawdzono, który rejestr bloku wystarcza. Nowa lista z pełnym stanem też ją czyści.

**Culling.** D3D CULL_CCW (domyślny) oryginał robi w układzie: zapala 0x2C04 bit 27 i bit 16
komendy. CULL_CW robi na CPU (trójkąt nie trafia do listy). Najpewniej układ odrzuca tylko jedną
orientację; drugą da się uzyskać zamianą kolejności wierzchołków (do sprawdzenia).

**Punkty i siatka.** Oryginał wysyła wtedy komendę bez bitu 15 i inne słowa (12 na trójkąt,
`docs/03`); nierozłożone, Quake 3 tego nie używa.

## Cel rysowania, bufor Z, szablon

| Rejestr | Zawartość | Pewność |
| --- | --- | --- |
| 0x2C50 | adres celu w pamięci karty (bajty) | pewne |
| 0x2C54 | pitch celu w bajtach, przy wymianie pitch oba sterowniki czyszczą bity 0–12. Przy COPY w bitach 16–31 jest 0x0C11 dla 565, 0x0C32 dla XRGB8888 i 0x0C33 dla ARGB8888 | pewne (32 bpp: `GLBENCH B`, 23.12.2026, [42](42-opengl-32bpp.md)) |
| 0x2C80 | prostokąt obcinania w pionie: bity 0–10 = dół (wiersz za prostokątem), 16–26 = góra, bit 15 = 1; oryginał wpisuje dół = wysokość celu, góra = 0. Inna góra zmienia też Z rysowanych trójkątów (do 3 kroków 2⁻²⁴ i ułamek nachylenia), bo układ zaczyna liczyć od innego wiersza; dół, lewa i prawa Z nie zmieniają ([42](42-opengl-32bpp.md), sekcja 5) | pewne (G1; góra z ICD Tridenta 6077, nożyczki w `GLBENCH x`, wpływ na Z w `GLBENCH G`) |
| 0x2C84 | prostokąt obcinania w poziomie: bity 0–10 = prawa (kolumna za prostokątem), 16–26 = lewa, bit 29 = 1 przy celu 565, 0 przy celu 32 bpp (tak zapisuje HAL 6046) | pewne (jw.) |
| 0x2C94 | maska zapisu koloru w układzie bitów ARGB 8888 także przy celu 565 (0x00FF0000 = R, 0x0000FF00 = G, 0x000000FF = B; 0 = bez zapisu koloru). Przy celu ARGB8888 dwie wartości nie działają jak maska: 0x00FFFFFF zapisuje alfę 0, a 0xFF000000 nic nie zapisuje. Samo RGB i samą alfę robi mieszanie (niżej) | pewne (`GLBENCH x`, 13.12.2026: maska 0xF800 zapisała G; `GLBENCH B`, 23.12.2026) |
| 0x2C24 | adres bufora Z (bajty) | pewne |
| 0x2C28 | bity 0–12 = pitch Z w bajtach; bit 13 = 1 zawsze; bity 16–17 = format (0 = 16 bit, 3 = 24 bit Z + 8 bit szablonu); bit 28 = bufor W; bity 29–31 = funkcja Z | pewne |
| 0x2C2C | stała 0x70000000 wysyłana przed buforem Z | pewne |
| 0x2C60 | maska zapisu szablonu (bity 0–7) | pewne |
| 0x2C64 | maska porównania szablonu (bity 0–7) | pewne |
| 0x2C68 | wartość odniesienia szablonu (bity 0–7) | pewne |
| 0x2C6C | adres bufora szablonu (ten sam co Z przy formacie 24+8) | pewne |
| 0x2C70 | bity 25–27 = funkcja szablonu, 22–24 = operacja przy niezdanym teście, 19–21 = przy niezdanym Z, 16–18 = przy zdanym; bity 0–15 = pitch bufora szablonu w bajtach (0x400 przy buforze 256 × 4 B) | pewne (pola i pitch: szablon w `GLBENCH x` zgodny z swrast) |

**Funkcja porównania** (Z, alfa, szablon): kod = D3DCMP − 1, czyli 0 nigdy, 1 mniejsze, 2 równe,
3 mniejsze lub równe, 4 większe, 5 różne, 6 większe lub równe, 7 zawsze (pewne).

**Operacja szablonu**: kod = D3DSTENCILOP − 1: 0 zostaw, 1 zeruj, 2 zastąp, 3 zwiększ z nasyceniem,
4 zmniejsz z nasyceniem, 5 odwróć, 6 zwiększ z zawinięciem, 7 zmniejsz z zawinięciem (pewne).

**Bufor W** (`ZENABLE` = USEW): oryginał zapala bit 28 i odwraca funkcję (mniejsze lub równe staje
się większe lub równe), bo układ zapisuje wtedy 1/w, a bliżej znaczy więcej (pewne, `GLDPROBE w`,
23.12.2026). Z wierzchołka nie ma wtedy wpływu. Przy buforze 16 bit wartość to liczba 4.12: cztery
bity wykładnika i dwanaście mantysy.

| 1/w | Zapisana wartość |
| --- | --- |
| 2,0 | 0xFFFF (nasycenie) |
| 1,0 | 0xF000 |
| 0,5 | 0xE000 |
| 0,3 | 0xD333 |
| 2⁻¹⁵ i mniej | 0x0000 |

Między wierzchołkami 1/w zmienia się liniowo. Kody funkcji są te same co dla Z. Przy formacie 24 + 8
liczba ma pięć bitów wykładnika i dziewiętnaście mantysy: 0x780000 dla 1/w = 1, 0x880000 dla 4, więc nie
nasyca się przy 2.

**Formaty Z zgłaszane przez HAL**: 16 bit, 32 bit (24 Z + 8 szablonu), 32 bit bez szablonu.
Kodowanie formatu 32 bit bez szablonu w 0x2C28 nie było mierzone.

## Włączniki 0x2C00 i 0x2C04

| Bit | 0x2C00 | Pewność |
| --- | --- | --- |
| 4 | zawsze 1 | pewne |
| 8 | test szablonu | pewne |
| 9 | tekstura skompresowana (DXT) w jednostce 0 | pewne (kodowanie) |
| 12 | Z-bias | pewne |

| Bit | 0x2C04 | Pewność |
| --- | --- | --- |
| 0 | dithering | pewne |
| 1 | mieszanie alfa | pewne |
| 2 | mgła | pewne |
| 3 | kolor zwierciadlany | pewne |
| 8 | perspektywa (zawsze 1; oryginał ignoruje `TEXTUREPERSPECTIVE`) | pewne |
| 9 | teksturowanie w jednostce 1 | pewne |
| 10 | teksturowanie w jednostce 0 | pewne |
| 15 | test alfa | pewne |
| 19 | zapis Z | pewne |
| 20 | test Z | pewne |
| 22 | kolejka zapisów w pamięci karty (`docs/03`, `docs/06`) | pewne |
| 27 | culling w układzie | pewne (kodowanie) |
| 6, 7, 18, 23, 25 | zawsze 1 w stanie D3D, znaczenie nieznane | — |

**Zapis Z nie zależy od testu Z** (pewne, `ALPHA0.EXE`, 26.12.2026): przy bicie 20 = 0 i bicie 19 = 1 układ zapisuje Z. Oryginał ustawia
bit 19 z samego `ZWRITEENABLE`, więc przy `ZENABLE=0` jego Direct3D zapisuje Z, choć według dokumentacji DirectX nie powinien.

Bit 5 włącza klucz koloru tekstury (pewne, `GLDPROBE k`, 23.12.2026): teksel, którego każda składowa
leży między 0x2D1C (dolna granica) a 0x2D18 (górna), oba ARGB 8888 i włącznie, nie jest rysowany. Zapis
Z też jest wtedy pomijany (pewne, test `t33` w `glide/tests`). Teksturą 565 może być również sam bufor głębi.
Teksele 565 układ rozwija przez powtórzenie bitów, z alfą 0xFF. Przy filtrze liniowym usunięte
teksele nie zostawiają obwódki. Dla palety porównanie jest po jej odczycie; dokładny kolor nie trafił
(różnica w najmłodszych bitach), działa za to alfa 0 we wpisie palety i zakres 0x00000000–0x00FFFFFF.

## Test alfa i mieszanie

**Nakładające się małe trójkąty tuż po sobie (prawdopodobne, 23.12.2026).** Ta sama lista losowych trójkątów, odtwarzana
na czystym obrazie, daje w ok. połowie przebiegów od 1 do 14 innych pikseli (`rchk` w `glide/replay.c`). Różnice koloru
leżą tam, gdzie pierwsze wiersze trójkąta z mieszaniem trafiają na ostatnie wiersze poprzedniego: układ czyta wtedy
czasem kolor sprzed niego. Dla Z jest tak samo. W grach i w obrazach testowych tego nie widać.

**0x2C34**: bity 29–31 = funkcja testu alfa, bity 16–23 = wartość odniesienia (pewne).
Piksel odrzucony przez test alfa oszczędza układowi ok. 2,5 ns, gdy mieszanie i tak nic by w nim nie zmieniło (16 bpp, pewne, `ALPHA0 t`).
**0x2C30, 0x2C38**: zero we wszystkich przebiegach.

**Filtr dwuliniowy zaniża alfę** (pewne, 23.12.2026, test `t36` w `glide/tests`). Układ ucina ułamki w obu
krokach filtra, więc stała alfa 255 dochodzi do testu jako 253 (76% pikseli), 254 (24%) albo 255 (0,4%).
Bez straty przechodzą tylko wartości z zerową młodszą tetradą, np. 128, oraz próbkowanie najbliższe.
Test „równe 255” odrzuca więc prawie całą nieprzezroczystą teksturę. `glide2x.dll` przesuwa próg o tę
stratę (`alpha_test` w `glide/cb.c`).

**0x2C3C, współczynniki mieszania** (pewne dla 565, XRGB8888 i ARGB8888): bity 16–31 = współczynnik
źródła, bity 0–15 = współczynnik celu, ten sam kod w obu połówkach.

| Współczynnik | Kod |
| --- | --- |
| zero | 0x0000 |
| jeden | 0x4100 |
| kolor źródła | 0x0420 |
| 1 − kolor źródła | 0x4520 |
| alfa źródła | 0x0820 |
| 1 − alfa źródła | 0x4920 |
| kolor celu | 0x1040 |
| 1 − kolor celu | 0x5140 |
| alfa celu | 0x0C40 |
| 1 − alfa celu | 0x4D40 |
| alfa źródła z nasyceniem (jako źródło) | 0x1500, bez alfy celu 0x0100 |

**„1 − kolor źródła” jako współczynnik celu nie dochodzi do 1** (pewne, `BLENDTST`, 27.12.2026). Przy czarnym źródle układ mnoży cel przez
255/256 i ucina ułamek, więc najciemniejsze stopnie (1–3 w R i B, 1–15 w G) tracą po jednym. Para „1 − kolor celu” z „jeden” daje ten
sam rachunek bez tej straty ([47](47-unreal-tournament.md) p. 1).

**Współrzędne x i y nie są zaokrąglane do ułamków piksela** (pewne, `EDGETST`, 27.12.2026). Piksel n należy do trójkąta, gdy lewa albo górna
krawędź jest w n albo przed nim; przy n + 0,000001 już nie ([47](47-unreal-tournament.md) p. 2).

Budowa kodu (pewne, `GLBENCH B`, wszystkie 72 pary na trzech formatach celu): bity 10–14
(maska 0x7C00) to współczynnik koloru, a bity 5–8 (0x01E0) osobny współczynnik alfy.

| Pole | 0 | 1 | 2 | 3 | 4 | 5 | „1 −” |
| --- | --- | --- | --- | --- | --- | --- | --- |
| kolor, bity 10–12 | zero | kolor źródła | alfa źródła | alfa celu | kolor celu | min(As, 1 − Ad) | bit 14 |
| alfa, bity 5–6 | zero | alfa źródła | alfa celu | | | | bit 8 |

„1 − zero” to jeden (0x4100). Oba pola można złożyć z różnych kodów, więc układ sam robi
`glBlendFuncSeparate`. Tak samo zachowuje się kolor albo alfę celu: pole z parą zero, jeden.
Cel bez alfy: oryginał zamienia alfę celu na jedynkę (0x4100), a 1 − alfa celu na zero. D3D BOTHSRCALPHA i
BOTHINVSRCALPHA to złożenie dwóch kodów.

## Mgła

| Rejestr | Zawartość | Pewność |
| --- | --- | --- |
| 0x2C08 | tryb: 0x10 = mgła z wierzchołka (alfa koloru zwierciadlanego), 0x1A = tablica liniowa, 0x1B = tablica wykładnicza (EXP i EXP2) | pewne |
| 0x2C0C | kolor mgły (RGB 888) | pewne |
| 0x2C10 | początek mgły (float) | pewne |
| 0x2C14 | 1 / (koniec − początek) (float) | pewne |
| 0x2CBC | 0x00020000 przed ładowaniem tablicy | pewne |
| 0x2CC0 | port danych tablicy: 64 słowa po 4 bajty = 256 wpisów, wpis 0 w najmłodszym bajcie pierwszego słowa | pewne |

Mgła z wierzchołka działa w ICD (`GLBENCH x`, obraz 224 zgodny z swrast): alfa słowa koloru
zwierciadlanego = współczynnik mgły GL (255 = bez mgły), kolor RGB 888 w 0x2C0C jako 0x00RRGGBB,
0x2C04 bit 2. Ten sam bit formatu (12) niesie kolor zwierciadlany (0x2C04 bit 3), dodawany po
teksturowaniu jak GL `SEPARATE_SPECULAR_COLOR` (pewne).

Tablica przy trybie wykładniczym rośnie od 1 do 255, czyli trzyma ilość mgły (0 = brak, 255 =
pełna). Quake 3 robi mgłę własnymi przebiegami z teksturą, więc w G4 wystarczy mgła z wierzchołka
i liniowa.

Indeks tablicy przy trybie 0x1B (pewne, `GLDPROBE m`, 23.12.2026) zależy tylko od 1/w wierzchołka, nie od
z, także przy buforze W. Skala jest logarytmiczna, 8 wpisów na podwojenie w. Wpis i obowiązuje do
w = 2^(⌊i/8⌋ − 7) · 8 / (15 − i mod 8) włącznie: dla w = 1 to 0x3F, dla w = 2 0x47, a cała tablica sięga
w = 2²⁴. Wzór zgadza się z pomiarem w 64 punktach od w = 1 do ok. 55 000. Układ nie interpoluje między
wpisami, więc na dużych trójkątach widać progi. Słowo koloru zwierciadlanego w wierzchołku nie jest
potrzebne.

## Z-bias

0x2C00 bit 12 włącza przesunięcie, 0x2C1C = −bias jako float (−1.0, −8.0, −16.0 dla `ZBIAS` 1, 8, 16),
0x2C20 = −(bias · 1024) − 1 jako liczba całkowita (0xFFFFFBFF dla 1). Pewne kodowanie, do sprawdzenia,
który rejestr działa przy buforze 16 bit. `glPolygonOffset` (Quake 3: naklejki) przeliczy się na
te dwa pola w G4.

## Tekstury

**Gniazda poziomów.** Układ ma wspólną pulę co najmniej 10 gniazd (0–9) na poziomy mipmap obu
jednostek. Oryginał używa 12 (0–11: adresy do 0x2D7C, pitch 0x2D94, szerokości do 0x2DAC,
wysokości do 0x2DC4; przy przepełnieniu dzieli je 6 + 6), ICD na razie 10 (12 do sprawdzenia
na sprzęcie, [38](38-druga-jednostka-tekstur.md)). Każde gniazdo ma adres, pitch, szerokość i wysokość:

| Rejestry | Zawartość gniazd | Pewność |
| --- | --- | --- |
| 0x2D50 + 4·n | adres poziomu w gnieździe n (bajty) | pewne |
| 0x2D80–0x2D94 | pitch: dwa gniazda na rejestr, bity 16–28 gniazdo parzyste, 0–12 nieparzyste; bity 29 i 13: oryginał zapala je we wszystkich gniazdach obu jednostek poza wspólnym rejestrem ostatniego gniazda jednostki 0 i pierwszego jednostki 1 (gdy pierwsze gniazdo jednostki 1 jest nieparzyste, obie połówki bez bitu). Na wybór poziomu nie wpływają ([38](38-druga-jednostka-tekstur.md)), znaczenie nieznane | pewne (pitch) |
| 0x2D98–0x2DA8 | szerokość: dwa gniazda na rejestr, w każdej połówce bity 12–15 = log2, bity 0–11 = szerokość w tekselach | pewne |
| 0x2DB0–0x2DC0 | wysokość, kodowanie jak szerokość | pewne |

Pitch to szerokość razy bajty na teksel, najmniej 16 bajtów. Dla DXT1 pitch = szerokość/2, dla
DXT2–5 = szerokość (4 i 8 bitów na teksel).

Jednostka 0 zajmuje gniazda od 0 (256×256 z mipmapami: 0–8). Jednostka 1 zaczyna od gniazda 9
w tych przebiegach. Gdy jednostka 1 jest wyłączona, oryginał wpisuje w gniazdo 9 dalsze wartości
jednostki 0.

| Rejestr | Zawartość | Pewność |
| --- | --- | --- |
| 0x2D38 | bity 28–31 = pierwsze gniazdo jednostki 0, bity 24–27 = pierwsze gniazdo jednostki 1; bity 15/14 = ramka U/V jednostki 1 | pewne |
| 0x2D30 | jednostka 0: bity 28–31 = ostatnie gniazdo (8 przy 9 poziomach, 0 bez mipmap), 24–25 = filtr mipmap (0 brak, 1 najbliższy, 2 liniowy), bit 27 = filtr anizotropowy, bity 16 i 19 = filtr pomniejszania liniowy, bity 10 i 13 = filtr powiększania liniowy, bity 0–9 = przesunięcie LOD (ułamek stałoprzecinkowy z 5 bitami po przecinku: +1.0 = 0x020, −1.0 = 0x3E0) | pewne (kodowanie), prawdopodobne (znaczenie bitów 28–31 i 0–9) |
| 0x2D34 | jednostka 1, układ jak 0x2D30 (0x90092520 dla jednej tekstury 128×128 w gnieździe 9); bity 0–9 zależą od filtra mipmap jednostki 1: bez mipmap bity 5–9 = gniazdo jednostki 1 (zero daje gniazdo 0), z mipmapami przesunięcie LOD jednostki 1 jak w 0x2D30, a pierwsze gniazdo daje 0x2D38 bity 24–27 ([38](38-druga-jednostka-tekstur.md); `first1 << 5` przy mipmapach przesuwało poziom o first1). W perspektywie jednostka 1 wybiera dokładniejsze poziomy niż jednostka 0 (pochodna bez członu z gradientem 1/w, prawdopodobne, 38) | pewne (bity 0–9), prawdopodobne (perspektywa) |
| 0x2DC8 | log2: bity 28–31 szerokość jednostki 0, 24–27 szerokość jednostki 1, 20–23 wysokość jednostki 0, 16–19 wysokość jednostki 1; młodszy bajt 0xFF | pewne |
| 0x2DD4, 0x2DD8 | skala współrzędnych jednostki 0 i 1: bity 16–31 = 4096/szerokość, 0–15 = 4096/wysokość (wyjątek: rozmiar 1 daje 0x400 i 0x4) | pewne (2–2048), do sprawdzenia dla 1 |
| 0x2D28 | kolor ramki (ARGB) | pewne |
| 0x2D08 | TEXTUREFACTOR (ARGB) | pewne |

Przy `MAXMIPLEVEL` = 2 oryginał przesuwa pierwsze gniazdo (0x2D38) na 2. Gdy tekstura ma jeden
poziom, oryginał nie wysyła przesunięcia LOD ani filtra mipmap.

**0x2D00, jednostka 0 (pewne):**

| Bity | Zawartość |
| --- | --- |
| 1–0 | adresowanie U: 1 zawijanie, 2 lustro, 3 obcięcie |
| 4–3 | adresowanie V, kody jak U |
| 2 | ustawiany przy DOTPRODUCT3 dla alfy; oryginał go potem nie gasi |
| 7 | 0 = zapis dotyczy jednostki 0, 1 = jednostki 1 (prawdopodobne, niżej) |
| 15–10 | format tekstury (tabela niżej) |
| 29–18 | operacja alfa jednostki 0 (kod 12-bitowy, tabela niżej) |

Ramka (BORDER) to kod obcięcia plus bit w 0x2D10 (jednostka 0: bit 15 dla U, bit 14 dla V) albo
0x2D38 (jednostka 1); sprawdzone obrazem (`GLBENCH c`, GLB231), kolor 0x2D28 jeden dla obu
jednostek. Przy włączonej jednostce 1 oryginał wysyła 0x2D00 dwa razy: z bitem 7
zgaszonym i ustawieniami jednostki 0, potem z bitem 7 zapalonym i adresowaniem jednostki 1.
Najpewniej rejestr ma dwa banki wybierane bitem 7 (do sprawdzenia na obrazie).

**Formaty tekstur** (bity 10–15 rejestru 0x2D00 dla jednostki 0; dla jednostki 1 ten sam kod
w bitach 2–7 rejestru 0x2D0C), pewne:

| Kod | Format |
| --- | --- |
| 0x02 | paleta 4 bit |
| 0x03 | paleta 8 bit |
| 0x08 | L8 |
| 0x0A | A8L8 |
| 0x18 | DXT1 (z 0x2C00 bit 9) |
| 0x19 | DXT2, DXT3 |
| 0x1A | DXT4, DXT5 |
| 0x20 | X1R5G5B5 |
| 0x21 | R5G6B5 |
| 0x22 | A1R5G5B5 |
| 0x23 | A4R4G4B4 |
| 0x24 | X8R8G8B8 |
| 0x25 | A8R8G8B8 |

**Paleta** (pewne, `GLDPROBE pfo`, 23.12.2026). Port 0x2CC0 przyjmuje ją porcjami po 16 słów, przed każdą
0x2CBC = bank · 0x10000 + numer pierwszego wpisu. Słowo ma kolejność ABGR (R w najmłodszym bajcie, jak
`PALETTEENTRY`), inaczej niż reszta rejestrów. Filtr liniowy działa na kolorach po odczycie palety,
a alfa z palety jest filtrowana i działa w teście alfa.

- Bank 0 należy do jednostki 0, bank 1 do jednostki 1. Gdy w chwili ładowania 0x2C04 ma zgaszony
  bit 9 (jedna tekstura), zapis trafia do obu banków; przy zapalonym tylko do wskazanego.
- Przy jednej teksturze oba potoki pikseli używają palet obu jednostek na zmianę. Po rysowaniu z dwiema
  różnymi paletami trzeba więc załadować paletę od nowa, inaczej co drugi piksel ma zły kolor
  (prawdopodobne: wniosek z czterech kolejności ładowania).
- Zmiana palety między trójkątami w jednej liście działa bez czekania i kosztuje ok. 6,8 µs.

**Adres i pitch** (pewne, `GLDPROBE a`, 23.12.2026). Adres tekstury ma dokładność 4 bajtów, młodsze
dwa bity układ pomija. Pitch 4 i 8 bajtów działa, także 24 i 40; 2 bajty już nie. Oryginał używa
co najmniej 16.

Formaty bump (DuDv) HAL zgłasza, ale oryginał wysyła dla nich kody zwykłych formatów 16 i 32 bit.
Rozmiary od 1×1 do 2048×2048, także prostokątne (np. 256×8, 2048×1), przechodzą.

## Kombinery

Dwie jednostki. Kolor: 0x2D04 (jednostka 0) i 0x2D14 (jednostka 1), bity 16–31 = operacja,
bity 0–15 = argumenty koloru i alfy. Alfa: operacja jednostki 0 w 0x2D00 bity 18–29, jednostki 1
w 0x2D10 bity 16–27. Wszystko pewne (kodowanie).

**Argumenty koloru.** Jednostka 0 ma pola 2-bitowe, jednostka 1 3-bitowe:

| Pole | Jednostka 0 (0x2D04) | Jednostka 1 (0x2D14) |
| --- | --- | --- |
| argument 1: źródło | bity 12–13 | bity 13–15 |
| argument 1: dopełnienie / alfa w kolorze | bit 10 / bit 11 | bit 11 / bit 12 |
| argument 2: źródło | bity 8–9 | bity 8–10 |
| argument 2: dopełnienie / alfa w kolorze | bit 6 / bit 7 | bit 6 / bit 7 |

Kody źródeł koloru: 0 specular, 1 diffuse, 2 tekstura tej jednostki, 3 TEXTUREFACTOR, 4 wynik
poprzedniej jednostki (tylko jednostka 1). W jednostce 0 „wynik poprzedniej” to diffuse (kod 1).
Specular z „alfą w kolorze” oryginał koduje jak sam specular.

**Argumenty alfy** (te same pola w obu jednostkach): argument 1 bity 4–5, dopełnienie bit 3;
argument 2 bity 1–2, dopełnienie bit 0. Kody: 0 diffuse, 1 wynik poprzedniej jednostki, 2 tekstura,
3 TEXTUREFACTOR. Specular oryginał koduje jak 1.

**Operacje koloru** (16 bitów, takie same w obu jednostkach) i **alfy** (12 bitów):

| Operacja D3D | Kolor | Alfa |
| --- | --- | --- |
| DISABLE | 0x2C04 bit 10/9 = 0 | 0xC00 |
| SELECTARG1 | 0x0400 | 0x400 |
| SELECTARG2 | 0x0C00 | 0x800 |
| MODULATE | 0x0010 | 0x008 |
| MODULATE2X | 0x0011 | 0x009 |
| MODULATE4X | 0x0012 | 0x00A |
| ADD | 0x0504 | 0x804 |
| ADDSIGNED | 0x0544 | 0x844 |
| ADDSIGNED2X | 0x0545 | 0x845 |
| SUBTRACT | 0x0084 | 0x084 |
| ADDSMOOTH | 0x0C14 | 0x80C |
| BLENDDIFFUSEALPHA | 0x0CA0 | 0x8A0 |
| BLENDTEXTUREALPHA | 0x0CA8 | 0x890 |
| BLENDFACTORALPHA | 0x0CA4 | 0x898 |
| BLENDTEXTUREALPHAPM | 0x052C | 0x514 |
| BLENDCURRENTALPHA | 0x0CB0 | 0x89C |
| PREMODULATE | 0x001C | jak SELECTARG1 |
| MODULATEALPHA_ADDCOLOR | 0x0508 | 0x000 |
| MODULATECOLOR_ADDALPHA | 0x0810 | 0x000 |
| MODULATEINVALPHA_ADDCOLOR | 0x050C | 0x000 |
| MODULATEINVCOLOR_ADDALPHA | 0x0B10 | 0x000 |
| BUMPENVMAP, BUMPENVMAPLUMINANCE | 0x0000 | 0x000 |
| DOTPRODUCT3 | 0xC05A | 0x000 i bit 2 rejestru 0x2D00 (jednostka 0) albo bit 0 rejestru 0x2D10 (jednostka 1) |

W obu polach najmłodsze dwa bity to skala wyniku (1×, 2×, 4×), a dodanie −0,5 (ADDSIGNED) to
bit 6 (prawdopodobne). Pełnego wzoru pól nie rozkładam, bo ICD potrzebuje tylko tej tabeli.

**Odpowiedniki trybów `glTexEnv`** (do G4): GL_REPLACE = SELECTARG1(tekstura) dla koloru i alfy;
GL_MODULATE = MODULATE(tekstura, poprzedni); GL_DECAL = BLENDTEXTUREALPHA dla koloru i SELECTARG2
dla alfy; GL_ADD = ADD dla koloru i MODULATE dla alfy. GL_BLEND nie ma odpowiednika w jednej
jednostce. `GL_ARB_texture_env_combine` mapuje się na tę samą tabelę (sprawdzone obrazem dla
REPLACE, MODULATE 1×/2×, ADD, ADDSIGNED 1×/2×, SUBTRACT, BLENDDIFFUSE/TEXTURE/FACTOR/CURRENTALPHA
z dopełnieniem i alfą w kolorze argumentów, `GLBENCH c`, GLB230), poza INTERPOLATE
z dowolnym argumentem.

## Rejestry jednostki 1 i inne

| Rejestr | Zawartość | Pewność |
| --- | --- | --- |
| 0x2D0C | bity 2–7 = format tekstury jednostki 1; 0x30000000 w bitach 28–31 | pewne |
| 0x2D10 | bity 16–27 = operacja alfa jednostki 1; bity 14/15 = ramka V/U jednostki 0; bity 30–31 = 1; 0x400 w bitach 0–15 | pewne |
| 0x2D74 | adres poziomu w gnieździe 9 (tu: tekstura jednostki 1) | pewne |
| 0x2D94 | gniazda 10 i 11 (pitch 0, zapalone bity 29 i 13) | prawdopodobne |

## Czego przemiatanie nie rozstrzygnęło

- Który wierzchołek daje kolor przy cieniowaniu płaskim (bit 5 komendy).
- Słowa punktów i linii.
- Format Z 32 bit bez szablonu.
- Czy 0x2D00 ma dwa banki wybierane bitem 7.
- `TEXCOORDINDEX`: nagłówki bez zmian, więc oryginał przestawia słowa wierzchołka.
- Ile gniazd ma pula poziomów i czy jest trzecia jednostka (tekstura 2048×2048 z mipmapami ma
  12 poziomów).

Te punkty sprawdzi etap G4 obrazami z naszego ICD, a część drugim przemiataniem (pulpit 32 bit).

## Odczyt całego MMIO i szukanie T&L (13.12.2026, `MMIOSCAN.EXE`, `work/results/tl/`)

`MMIOSCAN` czyta BAR1 0x0000–0xFFFF dwa razy (50 ms odstępu), pod Win16Mutex, przy bezczynnym
układzie, bez portów z efektami ubocznymi (lustro VGA 0x300–0x3FF, port danych 2D 0x2160–0x217F,
port wierzchołka 0x2820–0x286F). Tylko odczyt.

- Układ dekoduje wyłącznie 0x2100–0x2FFF. Cała reszta 0x0000–0xFFFF czyta się jako 0xFFFFFFFF,
  także 0x2380–0x27FF (pewne).
- Czytelne bloki: rejestry 2D 0x2100–0x21FF (lustrzane co 0x40/0x80), 0x2280–0x2284,
  jednostka list 0x2300–0x236C, stan 0x2800, format i komenda 0x2818–0x281C, 0x2A00–0x2AAC,
  0x2C00–0x2C04, 0x2F04–0x2F08 i 0x2F40–0x2F50.
- Pozostałe rejestry 3D (0x2C08–0x2DFF, w tym 0x2D94, który ICD przed chwilą zapisał) czytają się
  jako 0: rejestry stanu są tylko do zapisu (pewne). Odczytem nie da się więc znaleźć ukrytych
  rejestrów w dziurach tego obszaru.
- **0x2A00–0x2AAC (nowe, żaden sterownik tam nie pisze):** liczby zmiennoprzecinkowe i kolory
  jednego wierzchołka. W tym zapisie 0x2A00 = 319,5, 0x2A04 = 31,5, dalej 0,3125, 0,4375, 0,447, 0,385, 1,0,
  kolor 0xFF7F7F7F. 0x2A40–0x2A78 to samo, 0x2A80–0x2AAC inny układ pól.
  [Kontrole KY i KM](26-tnl-wybor-wierzcholka.md) wskazują w obu kopiach XYZ
  górny punkt ostatniego trójkąta, przy remisie lewy. Wybór pozostaje taki
  sam po permutacji kolejności wejścia. Nie przypisujemy kopii do konkretnych gniazd.
  [Kontrole KS–KN](30-tnl-pamiec-komendy-i-odrzucanie.md) pokazują, że po odrzuceniu
  2A1Ch może zawierać poprzednie RHW. Sprawdzać bit 0 w 2A28h i 2A68h.
  Dla badanych trójkątów 2A90h i 2A98h pokazują przyrost RHW wzdłuż krawędzi,
  a 2A94h analogiczny przyrost Z ze skalą 2³⁰.

Wniosek dla T&L: nie ma czytelnego bloku na macierze, światła ani wierzchołki nieprzekształcone;
jedyny nieznany blok trzyma wierzchołek już w pikselach ekranu. Ukrytych rejestrów tylko do zapisu
w 0x2C00–0x2FFF to nie wyklucza; sprawdzenie wymagałoby zapisów próbnych do nieznanych rejestrów
(ryzyko zawieszenia układu). Razem z analizą sterowników (`docs/03`): brak śladu sprzętowego T&L.
