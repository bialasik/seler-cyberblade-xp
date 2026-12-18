# CyberBlade XP 9910 na Windows 98. Gdzie odzyskać czas i zgodność

15.12.2026 · Tecra 8200, rewizja 63h, 16 MiB · analiza statyczna.
Podstawą są źródła projektu i lokalne listingi Tridenta 6.50.6046 (Toshiba),
6.50.6077 (w tym ICD) oraz NVIDIA 2.08. Adresy DLL to VA z danej wersji,
adresy DRV to segment i offset z listingu. G oznacza wspólną strukturę
sterownika. **Pewne z kodu** oznacza, że widać wybór wartości i miejsce jej
użycia. O poprawności obrazu i czasie na rewizji 63h rozstrzygają dopiero
pomiary. Wszystkie czasy poniżej pochodzą z wcześniejszych prac w repozytorium.

## Decyzja architektoniczna

Zachować działający sterownik ekranu, mini-VDD, przydział powierzchni oraz
obsługę trybów, LCD, DOS, GDI i wideo. Zachować dwa wejścia wymagane przez
system, HAL DirectDraw/D3D i ICD OpenGL. **Wspólna powinna być kontrola
dostępu do silnika, pamięci i zmian trybu. Kod tworzący polecenia powinien
działać po stronie wywołującego.** To pozwala przyspieszać każdą ścieżkę
osobno i zachować oryginalny D3D przez cały okres prac.

| Obciążenie | Co już wiadomo | Decyzja |
|---|---|---|
| DirectDraw, wiele małych operacji | Klatka DDTEST z 1 ms CPU spadła z 3327 do 1663 µs po N1 z kolejką | Zachować MMIO i kolejkę 2D. Rozszerzyć bezpieczny zakres formatów |
| D3D w oknie | E1 zmniejszyło czas `vb` z 9,7 do 6,7 ms i `tris` z 7,9 do 6,7 ms | Najpierw usunąć zbędne bariery i odtwarzanie stanu w oknie |
| D3D na pełnym ekranie | W badanym przypadku DP2 kosztowało 0,19 µs/trójkąt, ok. 15% czasu układu | Własny parser DP2 dopiero dla wykazanego problemu. Czas równoległy z GPU nie przekłada się wprost na FPS |
| GL, pbuffer i grafika 2D | W menu Tibii po ominięciu części konwersji i powtórzeń średnia spadła z 632 do 46,55 ms | Rozwinąć śledzenie wersji obrazu i operacje w pamięci karty |
| GL, duże powierzchnie 3D | W zbadanym demo HAL nie miał wywołań na klatkę. Przy 1024×768 sama kopia na ekran mogła kosztować ok. 5,6 ms | Najpierw prezentacja i liczba odczytów i zapisów piksela |

Źródła liczb i warunki porównań w [06](06-tryb-new.md),
[09](09-wydajnosc-opengl-16bpp.md) i [11](11-tibia.md). Żadna z tych
próbek nie określa średniej dla zbioru gier. Nie sumować czasu oczekiwania
CPU z czasem pracy GPU, na którą czekał.

## 1. Można rozważyć ICD działający z fabrycznym HAL-em

W [07](07-opengl.md) zidentyfikowano już escape `0x1100`. Zestawienie
obu stron wywołania pozwala teraz opisać protokół przydziału. To inna
funkcja niż `0x1101`, która identyfikuje ICD dla opengl32.

W `work/out/trid9910.drv.asm` procedury `1000:B450` i `1000:B294` wybierają
podfunkcję po pierwszym słowie wejścia. G zaczyna się w DGROUP pod `652A`.
ICD 6077 w `work/out6077/TRIDICDF.DLL.asm` wywołuje ExtEscape z wejściem
44 B i wynikiem 4 B. Wskaźniki w tabeli dotyczą 6046.

| Podkod | Gałąź DRV 6046 | Wynik | Wywołujący ICD 6077 |
|---|---|---|---|
| `64h` | `B303` | wartość G+4C, baza MMIO | `69013620` |
| `67h` | `B34E` | adres G+56, początek słów flag | `690132C0` |
| `69h` | `B397` | adres G+DD, blok opisujący pamięć list | `69013440` |
| `6Ch` | `B3BE` | adres G+88, bajt sygnalizacji pracy | `690134C0` |
| `6Dh` | `B426` | adres G+06 | `690135B0` |

W 6077 G jest pod `67F6`, a DRV przy `1000:BAF2` i `1000:BB3D` bierze
`684E` i `68D5`. Odpowiada to G+58 i G+DF. Sens podkodów jest stabilniejszy
od adresów wewnątrz DLL. Nie wystarczy przesunąć wszystkich pól o dwa bajty.

**Powiązanie z przydziałem.** HAL 6046 w końcówce `B00BE56E` wypełnia
blok zwracany przez `69h`. Jeśli R jest zwróconym adresem, pod R+0 jest
wskaźnik D na drugi opis (`B010C940` w 6046). Pod R+4 i R+0C są początek
i koniec zakresu liniowego, pod R+14 adres początkowy dla GPU. ICD 6077
w `69013690` czyta te pola i zapamiętuje D+1C jako miejsce na HWND,
jeśli D istnieje. Nie są to dwa niezależne przydziały AGP.

**Przejęcie.** W `69013780` i `690138D0` ICD używa blokady Win16.
Pierwsze słowo flag musi mieć zgaszony bit 18. W drugim wymagany jest bit 8,
a wykluczają dostęp bity 6, 7 i 29. ICD ustawia bit 29, wpisuje HWND
i dzieli zakres na dwie połowy po najwyżej 4 MiB, każda z marginesem 4 KiB.
Przy zwolnieniu kasuje bit i HWND. Przy kolejnym wejściu sprawdza IsWindow
dla osieroconego właściciela. W `69011A28` wynik wybiera między wysyłaniem
list (`6900F870`) i MMIO (`6900F1A0`).

**Korekta do [06](06-tryb-new.md).** Bit 29 drugiego słowa ma udokumentowanego
tu użytkownika w OpenGL. Przypisanie obu bitów 7 i 29 kompensacji ruchu jest
zbyt szerokie. W 6046 widać związek bitu 7 z MC przy `B00B310E`, a bitu 6
z D3D przy `B00BF564` i `B00F219A`. Warunek bitu 29 widać m.in. w Lock
`B00B4082`, Blt `B00BBDC2`, Flip `B00B3A5F` i obsłudze kontekstu
`B00BF550` / `B00BF5DE`. W HAL-u 6077 Lock `B00B44A7` i Blt `B00BC26F`
mają osobne przejście do `B00BF834`, które m.in. odpytuje `2370h`.
W 6046 ominięcie ścieżki list nie dowodzi identycznego czekania.

| Wariant | Korzyść | Granica |
|---|---|---|
| Fabryczny HAL + ICD przez escape | Możliwy prosty wariant instalacyjny bez zależności ICD od prywatnych RVA HAL-a | Ustalić ważność przydziału po DriverInit, przejścia D3D/GDI, zwrot silnika, utratę trybu i odtwarzanie stanu |
| Cienki pośrednik + wspólna kontrola dostępu | **Wariant docelowy**. Zachowuje N1, możliwość E1 i kontrolę czasu życia pamięci | Obsługa zależności od konkretnej wersji w jednym miejscu, z powrotem do oryginału przy niezgodności |
| Cały D3D napisany od nowa | Pełna kontrola stanu i kolejkowania, gdy oryginał rzeczywiście przeszkadza | Najwyższy koszt zgodności. Nie usuwa kosztu rasteryzacji ani T&L runtime |

Nie łączyć obu protokołów. W trybie `new` funkcja `orig_mmio` celowo
ustawia bit 18 poza D3D, więc oryginalny ICD odmówiłby wtedy przydziału.
Sam HWND może zostać użyty ponownie. Bit 29 nie zapewnia wyłączności
względem wszystkich użytkowników silnika. Ścieżka MMIO również wymaga
uzgodnionego dostępu. Przy braku potwierdzenia pozostaje ścieżka programowa.

## 2. Konkretna luka w obecnym podziale pracy

W `hal/newhal.c:icd_lists` HAL publikuje maskę buforów z pominięciem
bieżącego i następnego bufora oryginału. W `gl/hw.c:tgl_list_open` ICD
wybiera pierwsze dwa dostępne lub dzieli jeden. Nie zajmuje ich we wspólnej
masce. `icd_contexts` jest licznikiem. `owner` rozróżnia HAL i ICD.

Poniższy przebieg wynika z kodu i wymaga potwierdzenia na sprzęcie.

1. Proces A zaczyna budować listę po wyjściu z Win16Mutex. Proces B może
   wybrać te same adresy. Nawet przy jednym procesie OpenGL nowy kontekst
   D3D może odebrać pierścień.
2. Proces A nadal wpisuje słowa do pamięci AGP. `list_flush` dopełnia listę
   i wykonuje barierę WC, dopiero później sprawdza `list_gen` pod blokadą.
   To może zatrzymać start starej listy, lecz zapis do cudzego zakresu już zaszedł.
3. Dodatkowo `list_speed` przy włączonym logowaniu zapisuje 64 KiB do drugiego
   odcinka. Minimalna akceptowana długość to 4096 DWORD, czyli 16 KiB.
   To błąd warunku granicznego, bez dowodu wystąpienia tak małego odcinka na Tecrze.

**Projekt uproszczenia.** Jeden blok wspólny dla urządzenia i mały moduł C
kompilowany do obu DLL. Wspólne definicje pakietów, warunków bezczynności
i formatów. Każdy klient buduje własne polecenia. Wspólna decyzja zapada
przy rezerwacji zakresu, starcie listy, zmianie właściciela i zwolnieniu zasobu.
Nie potrzeba nowego procesu, wywołania HAL na trójkąt ani tłumaczenia GL na D3D.

| Co śledzić osobno | Kiedy wolno użyć ponownie |
|---|---|
| Zakres listy i jego autor, identyfikator procesu, kontekstu i pokolenie trybu | Po zamknięciu zapisu przez autora i potwierdzonym końcu pobierania przez GPU |
| Tekstura, cel, Z i paleta użyte w partii | Po zakończeniu odpowiadającej pracy silnika albo przez nową wersję pamięci |
| Stara strona ekranu | Po przyjęciu przełączenia przez układ i wykluczeniu innych użytkowników |
| Zapamiętany stan rejestrów | Tylko przy ciągłości właściciela i pokolenia. Po cudzej pracy wysłać pełny wymagany stan |

To logiczne terminy ważności. Dopóki brakuje dokładniejszego sygnału końca,
potwierdzeniem jest dotychczasowe oczekiwanie na odpowiednie silniki. Sam
licznik CPU nie daje informacji o ukończeniu pracy GPU.

Najtańsza ścieżka to sekwencyjny zapis w wyłącznie przydzielony zakres WC.
Jeśli HAL nie może zagwarantować wyłączności przez cały zapis, tworzyć gotowe
pakiety w zwykłym RAM. Dopiero po ponownej walidacji pod blokadą skopiować
zamkniętą partię do bezpiecznego zakresu, wykonać barierę WC i wystartować.
Chronić też samą kopię. Wycofanie przydziału musi wstrzymać nowych autorów
i poczekać na zwrot starych bez blokowania im drogi do wyjścia. Po utracie
trybu odrzucić stare adresy. Nie czekać na aplikację z zajętym Win16Mutex.

Obecne `agp_dioc` zachowuje wynik IOCTL `8002h` między DriverInit.
Nie wydziela to prywatnego końca dla ICD. Zmiana zgłaszanego rozmiaru
przydziału zmienia rachunek buforów oryginału. Prywatną część wolno uznać
za dostępną dopiero po wykluczeniu nakładania z całą stertą i listami po
każdej inicjalizacji. Prościej zacząć od jednego autora list na urządzenie.

Historycznie zapis WC dał 588 MB/s, odczyt ok. 16 MB/s ([09](09-wydajnosc-opengl-16bpp.md)).
Odczyt 64 KiB w tym tempie trwałby ok. 4 ms. Wszystkie korekty, porównania
i zmiany kolejności robić w RAM przed publikacją. Dodatkowa kopia RAM → WC
też kosztuje, więc zachować możliwość bezpośredniej emisji.

## 3. Zmiana modelu tekstur. Zachowywać to, co GPU już ma

### Dwie pamięci i kilka wersji tego samego obrazu

**Korekta do [03](03-analiza-sterownika-win98.md) i [06](06-tryb-new.md).**
G+10D nie jest ogólną bazą AGP. W HAL-u 6046 przy `B00BCE7D` widać
FB + 16 MiB pod warunkiem G+5E bit 3. W 6077 odpowiada mu G+10F przy
`B00BDC74`. DRV 6046 w `1008:DFA8–E055` obsługuje dodatkowy obszar
16 MiB zależny od P+543 i maski C0h. W `1008:E093–E0D5` oddzielnie
występuje maska 02h, sterta z flagami 19h i rozmiarem P+547. ICD 6077
w `69015DEF` i okolicy także rozróżnia adres względem dodatkowej bazy.
Na Tecrze G+5E = 74E0h, bit 3 zgaszony. Nie ma podstaw, aby z bitów
`2128h` wyprowadzać działające kopiowanie 2D do AGP na potrzeby ReadPixels.

Za to tekstury AGP mają własne kodowanie. [09](09-wydajnosc-opengl-16bpp.md)
opisuje `B00C1350` i `B00C1650`, pola `2D0Ch` i `2D04h` oraz historyczny
przydział 20 MiB na tekstury. Pełne osiem warstw 1:1 trwało 20,08 ms w VRAM
i 19,97 ms w AGP, z mipmapami w innej próbie 3,34 i 3,36 ms. Oznacza to,
że w tych scenach można szukać korzyści w **pojemności i unikaniu czekania**
nawet przy zbliżonym tempie próbkowania.

Proponowana polityka dotyczy `gl/hwtex.c` i `gl/surf.c`.

1. Zostawić w VRAM cele, Z, obraz wyświetlany i najczęściej używane tekstury.
   Tekstury duże, rzadkie i dynamiczne dopuścić do odrębnej puli
   `DDSCAPS_NONLOCALVIDMEM`, tak jak w `tools/tecra/bench/d3dbench.c`.
   Obecne sprawdzanie lokalnego `fpVidMem` w `surf.c` nie nadaje się do tego.
   Ustalić osobno adres dla CPU, adres GPU, wyrównanie i trwałość po Restore.
   Nie pożyczać miejsca z buforów poleceń.
2. Dziś `tex_subimage2d` zaznacza poziom, `tex_load` kopiuje całe wiersze
   całego poziomu, a `maybe_busy` może wymusić `engine_sync`. Zapamiętywać
   zmienione prostokąty. Zmiana 32×32 w istniejącym RGBA8 1024×512 to
   4 KiB wobec 2 MiB pełnego poziomu. Stosunek 512 dotyczy bajtów.
   Przy dużej liczbie wycinków scalać je lub przejść na pełne ładowanie.
3. Gdy GPU jeszcze czyta poprzednią wersję, zapisać następną w wolnym miejscu
   i skierować do niej kolejne polecenia. Przy pełnej wymianie wystarczy nowa
   treść. Przy częściowej potrzebna jest poprzednia zawartość poza zmianą.
   Wykorzystać kopię w RAM albo drugą aktualną wersję z historią zmian.
   W przeciwnym razie bezpieczniej poczekać. Ograniczyć sumę wersji budżetem.
4. Zmiana adresu unieważnia gotowe pakiety, zmiana treści także metadane alfa,
   narożników, czarnych krawędzi i mipmap. Zachować kanoniczną wersję dostępną
   dla swrast. [Restore](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-restore)
   odzyskuje pamięć powierzchni, aplikacja lub sterownik musi odtworzyć treść.

### Sprzętowy pbuffer także przy pulpicie 16 bpp

Najciekawszy przypadek dla GUI, gier 2D i renderowania do tekstury. W
`gl/hwtex.c:pb_copy` CPU porównuje i zamienia R/B piksel po pikselu.
`mirror_rb` i `mirror_tex` pamiętają jedną parę. W [11](11-tibia.md)
bufor 640×480 aktualizuje tylko część tekstury 1024×512. Samo przypisanie
obu obiektom jednego adresu zepsułoby resztę tekstury lub późniejszy odczyt.

Pierwszy użyteczny wariant to dwa obrazy 32-bitowe w VRAM i uporządkowana
kopia wycinka na GPU, z zachowaniem orientacji Y, alfy, pitch i zawartości
poza wycinkiem. Trzeba ustalić widoczność zapisu dla pamięci podręcznej
tekstur. Dopiero przy zgodnym układzie, pełnym pokryciu i braku transformacji
piksela można współdzielić wersję aż do pierwszego zapisu. Gdy aplikacja
odtwarza poprzedni obraz z tekstury i rysuje nowy, rozdzielić źródło i cel.
Odczyt CPU, swrast, współdzielony kontekst, generowanie mipmap i zmiana
formatu wymagają aktualnej treści. Zachować obecną ścieżkę RAM, jeśli
przejścia przez CPU są częste. Obowiązuje wynik określony przez
[glCopyTexSubImage2D](https://learn.microsoft.com/en-us/windows/win32/opengl/glcopytexsubimage2d).

### Użyć palety jako bezstratnej kompresji

`tex_load_ci` rozwija indeksy na CPU i po zmianie palety ładuje teksturę
ponownie. Tymczasem oba HAL-e zawierają procedury ładowania dwóch banków.
Wybór przez `2CBCh`, dane przez port `2CC0h`. W listach po selektorze
widać `7FB04330h` i grupy po 16 słów. Dekoder musi odróżniać serię do
portu od kolejnych rejestrów.

| Bank | Przeznaczenie | Punkty w listingach |
|---|---|---|
| 0 i 1 | palety, drugi wybiera 10000h, alfa zachowana lub wymuszona na FFh | HAL 6046 `B00E1DCC`, `B00E312F`, `B00E35CD`. HAL 6077 `B00ED175`, `B00ED582` |
| 2 | tablica mgły, 64 słowa | 6046, wyszukać zapis 20000h do 2CBCh |
| 3 | wzór wielokąta, 32 wiersze | 6046 `B00E1C9E`, `B00E303A`. ICD 6077 `6900F50D`, `690102A3` odwraca kolejność wierszy |

Najpierw rzeczywiste tekstury indeksowane P8 i animacja palety. Potem
**wykrywanie dokładnie reprezentowalnych tekstur**. Jeśli po ustaleniu
formatu wszystkie używane poziomy mają łącznie najwyżej 256 różnych kolorów,
można spróbować zapisać je jako indeksy. Po napotkaniu koloru 257 przerwać.
Tekstura 256×256 zajmie 64 KiB indeksów i 1 KiB palety zamiast 256 KiB
RGBA8 lub 128 KiB w formacie 16-bitowym, przed wyrównaniem. Opłaca się
szczególnie przy wielu obiektach z tą samą paletą. Małe, często zmieniające
się tekstury z różnymi paletami mogą na tym stracić.

Warunki dopuszczenia to identyczna ekspansja bitów, filtrowanie kolorów po
odczycie palety, zgodność alfy, mipmap, dwóch jednostek i zmian banków.
Do tego czasu pozostawić rozwijanie w CPU. Żadnej redukcji liczby kolorów.

## 4. Konkretne formaty i stany, które usuwają przejścia do swrast

### Cel 3D i alfa

HAL 6046 w `B00F7AB0` rozpoznaje maski powierzchni, buduje pole +53C,
a przy `B00E1A79` zapisuje `2C54h`. ICD 6077 w `69014E90` rozróżnia
liczbę bitów koloru i alfy, następnie używa +2CF28 i +2CF30 przy
`6900F274` i `6900F238`. Obie ścieżki zgadzają się dla poniższych
formatów poza 4444, który w tym porównaniu pochodzi z ICD.

| Cel | Część stała 2C54h przy ROP COPY, przed dodaniem pitch |
|---|---|
| X1R5G5B5 | `0C100000h` |
| R5G6B5 | `0C110000h` |
| A4R4G4B4 | `0C120000h` |
| A1R5G5B5 | `0C130000h` |
| X8R8G8B8 | `0C320000h` |
| A8R8G8B8 | `0C330000h` |

Kod czyści niskie 13 bitów przed wstawieniem pitch. To powód, by zachować
ostrożność z opisem 16 bitów w [08](08-rejestry-3d.md). Odrzucać
niezweryfikowane pitch ≥ 8192 B. Samo maskowanie większej wartości
zmieniłoby adresowanie wierszy.

**Mieszanie.** ICD 6077 w `69014330` zamienia enumy GL na +2CF14,
zapis do `2C3Ch` jest przy `6900F435`. Źródło zajmuje górne 16 bitów,
cel dolne. Dodatkowe potwierdzenie dają tablice HAL 6077
`B0126688/B01266C0` używane przy `B00EB722/B00EB766`. Tablice 6046
`B010E28C/B010E2C4` przy `B00E191E/B00E1962` różnią się.

| Współczynnik | Kod 6077 | Spotykane uproszczenie 6046 dla celu bez alfy |
|---|---|---|
| DST_ALPHA | `0C40h` | `4100h` |
| ONE_MINUS_DST_ALPHA | `4D40h` | `0000h` |
| SRC_ALPHA_SATURATE, źródło | `1500h` | `0100h` |

To koryguje hipotezę `2040h` z [08](08-rejestry-3d.md) i ocenę różnic
między HAL-ami z [07](07-opengl.md). Kody z 6077 wymagają potwierdzenia
na 9910 rev. 63h, zwłaszcza osobnego wyniku kanału A.

W `gl/hwtri.c:eval_buffers` przepuszczamy dziś tylko RGB565. Rozszerzyć
najpierw o XRGB8888 z prezentacją przez sprawdzoną ścieżkę DirectDraw,
później o ARGB8888. W `surf.c` oba mogą mieć `MESA_FORMAT_ARGB8888`.
Trzeba uwzględnić rodzaj powierzchni i format bazowy. Razem zmieniają się
Clear, maski kanałów, reguły `blend_factor`, równania RGB i A, odczyt,
`present_list` i `present_flip`. Samo odblokowanie formatu w jednym miejscu
da nieprawidłowy obraz. Dwa obrazy 1024×768×32 i Z24S8 zajmują już 9 MiB
przed wyrównaniem i innymi przydziałami. To kolejny argument za pulą AGP.

### Mniejsze luki w zgodności

- `eval_tex` używa `FFFFFFFFh` jednocześnie jako bieli i oznaczenia braku
  stałej. Biała stała jednostki 0 i inna w jednostce 1 mogą przejść
  niezauważone. Oddzielić informację o zajęciu. Następnie dopuszczać wspólny
  rejestr, gdy używane kanały obu stałych są zgodne. Uwzględnić argument
  RGB pobierający alfę. To może też zmniejszyć liczbę przejść do swrast.
- `build_tex_block` skraca łańcuchy po przekroczeniu dziesięciu gniazd.
  Jawnie sprawdzać, czy usunięte poziomy są osiągalne dla danego filtra
  i zakresu LOD. Gdy są potrzebne, skrócenie zmienia wynik.
- Dla `F_LOGIC` ICD 6077 w `69014E90` wybiera ROP przez tablicę
  `690D2048`. Dla części `F_POLY` rozważyć bank 3 dla polygon stipple.
  Sprawdzić początek wzoru względem okna, maski i odwrócenie Y. Te ustalenia
  nie rozwiązują automatycznie wygładzania krawędzi ani wszystkich trybów linii.

## 5. Co rzeczywiście robi TNT i co da się przenieść

W `work/outnv208/` warto porównać trzy wejścia w sterowniku NVIDIA 2.08.

| Listing | Ślad | Wniosek |
|---|---|---|
| NV4DISP.DRV | `1000:0670–06F6` | Również część ekranowa zna mechanizm publikacji poleceń |
| NV4DD32.DLL | `B00B1756`, `B00B1776`, `B00B178D` | Zapisy i odczyty położenia w kolejce. Osobne odpytywanie przy `B00B545F` jest zgodne z mechanizmem powiadomień |
| NV4OGL.DLL | `69595AE0`, `69595BE0`, `69595C20` | ICD sam obsługuje bufor poleceń, pozycje +40h i +44h oraz zawijanie przez polecenie skoku |

Interpretacja PUT i GET odpowiada opisowi
[DMA pusher w envytools](https://github.com/envytools/envytools/blob/master/docs/hw/fifo/dma-pusher.rst).
Z tych miejsc nie wynika wspólny fizyczny bufor wszystkich klientów ani
zakończenie rasteryzacji po dojściu GET do PUT. Na Tridencie znamy uruchomienie
listy przez adres, długość i start (`234Ch/2350h/2354h/2368h`). Brak dowodu
na możliwość bezpiecznego dopisywania do niej w locie. W dotychczasowym G5
transfer zajmował 9,5 z 9,8 ms oczekiwania. Samo rozdzielenie końca transferu
i końca rysowania pozostawiało tam tylko ok. 0,3 ms różnicy.

**Co przenieść do 9910.** Budować gotowe, zamknięte partie w czasie pracy
GPU. Rozmiar dobierać do kosztu pracy i granic zależności. Pierwszą sensowną
partię wysłać wcześnie, gdy GPU stoi. Gdy pracuje, scalać drobne partie, o ile
nie ma odczytu, zmiany właściciela, wymaganej prezentacji lub ryzyka zagłodzenia.
Kilkaset bajtów poleceń wypełniających ekran może być droższe od wielu KiB
małych trójkątów. Sam limit `listkb` słabo opisuje obciążenie. Jako wskazówkę
wykorzystać wymiary blitów, liczbę prymitywów i dostępne już oszacowania pola.
Nie dodawać kosztownej analizy każdego piksela na CPU.

### Nietypowy trop z własnego HAL-a Tridenta

W 6046 ścieżka `B00BD97E`, wywoływana z okolic EndScene `B00BDCAE`,
zawiera wielokrotne starty listy przy `B00BDA4D`, `B00BDAEB`,
`B00BDBB3`, `B00BDC68`. Widać zmianę obszaru i adresowania w kodzie AA,
w tym wariant dla ćwiartek 512×384. Warunek aktywacji znaleziony dla 640
nie przesądza, że na Tecrze wykonywana jest też druga gałąź. Pole kontekstu
+294 jest związane z tą ścieżką. To nie jest dowód sprzętowego renderowania
kafelkowego.

Własne zastosowanie tej obserwacji to **wielokrotne użycie gotowego fragmentu
listy** z kilkoma polami do uzupełnienia w RAM. Najpierw bloki stanu materiału,
formatu wierzchołka, celu i tekstur. Później powtarzalne partie 2D i listy
wyświetlania GL o znanych zależnościach. Zmienić wyłącznie adresy, pitch
i prostokąt, jeśli pozostała treść rzeczywiście jest stała. Gotowe
wierzchołki ekranowe wolno zachować tylko przy zgodnych macierzach, viewport,
oświetleniu, obcinaniu i danych wejściowych. Nie buforować cudzych wskaźników
klienta. Dla każdej nowej generacji zasobów rozwiązać adresy ponownie.
Nie odtwarzać fragmentu z efektem ubocznym, takim jak Flip, po błędzie.

Analogią są odrębne obiekty stanu oraz wyraźne granice wysyłania pracy
w [Gallium](https://docs.mesa3d.org/gallium/context.html). Wystarczą małe
struktury i funkcje C. Obecne `build_tex_block` i cache rejestrów stanowią
początek. Kolejny krok to ograniczenie ponownej walidacji tekstur przy zmianie
niezwiązanego stanu. W [09](09-wydajnosc-opengl-16bpp.md) historycznie było
to ok. 0,84 ms CPU na klatkę. Przy ograniczeniu przez GPU odzyskany czas CPU
może w całości pozostać niewidoczny na liczniku FPS.

### Krótsze wierzchołki przed asemblerem

ICD 6077 przy `69013C8D–69013F04` warunkowo wybiera pola wierzchołka
i perspektywę. W 6046 przy `B00BCFFE` widać też różne wartości `2C00h`
w wariantach listy i MMIO. Nie ma podstaw do traktowania bitu 0 jako
uniwersalnego przyspieszacza. Najpierw określić minimalny zestaw atrybutów
dla każdej klasy operacji. Płaski prostokąt bez Z, tekstur i interpolacji
może potencjalnie używać XY i koloru stałego `2C90h`. Zmniejszenie rekordu
z pięciu słów do dwóch oszczędza 60% jego bajtów przed kosztem zmiany stanu.
Opłaca się przy dłuższych seriach. RHW można pominąć dopiero przy wykazanej
równoważności interpolacji, mgły, obcinania i LOD.

W 6046 przy `B00F222E–225F` widać warunki ścieżki bufora wierzchołków,
przy `B00F9D10` kodowanie kroku w bajtach przesuniętego o 9, a przy
`B00FA023–FA19A` powiązanie drugiej jednostki z `7FD5h`. Kod częściowo
odpowiada już badanym wariantom [12](12-tnl.md). Zapis `10h` do `2F60h`
pojawia się też przy tworzeniu kontekstu. Ani on, ani pakiety `7FDx` nie
dowodzą przekształcania wierzchołków w układzie. Na 9910 pozostałbym przy
T&L w CPU. Jeśli uda się potwierdzić pobieranie indeksowane, zysk dotyczy
przede wszystkim objętości ponownie wysyłanej geometrii.

### Gdzie ręczny asembler ma sens

W NV4DD32 przy `B00E25B0` widać kopie bloków 64 B z doborem instrukcji
MOVAPS/MOVUPS do wyrównania. NV4OGL przy `695BC67F–695BC6FC` wykonuje
pakietowe działania SSE na składowych wektora. To dwa różne problemy.
Projekt w `gl/Makefile` już włącza wyspecjalizowane moduły x86 Mesy.
Historyczna zmiana globalnych flag kompilatora w [09](09-wydajnosc-opengl-16bpp.md)
nie wykazała przełomu.

| Kandydat | Warunek opłacalności i poprawności |
|---|---|
| MMX dla zamiany R/B, pakowania kolorów i testu alfa w ciągłych odcinkach RAM | Tylko gdy nie można usunąć kopii. Porównanie całych bloków, osobna końcówka, EMMS przed powrotem do x87 |
| Wyspecjalizowana emisja najczęstszych układów wierzchołków | Najpierw wybrać funkcję raz dla partii. Połączyć pobranie, pakowanie i zapis bez tymczasowego rekordu, zachować zaokrąglenia i clipping |
| SSE dla transformacji bloków i dużych kopii | Tylko po sprawdzeniu CPU i obsługi XMM przez system. Pentium III nie ma SSE2. Zostawić C dla małych i niewyrównanych danych |
| Zapisy do WC | Pełne kolejne bloki, bez odczytu wstecz. Porządek względem startu MMIO jest obowiązkowy. Nie zakładać przewagi MOVNT nad zwykłym zapisem do już skonfigurowanego WC |

Kontekst dla P6 daje [podręcznik optymalizacji Intela](https://download.intel.com/design/PentiumII/manuals/24512701.pdf).
Nie przepisywałbym w ASM obsługi kontekstów, parsera DP2, blokad, LRU ani
procedur oczekiwania. Jeśli pętla zajmuje 10% czasu krytycznego, nawet
dwukrotne przyspieszenie daje 5% krótszą klatkę. Usunięcie synchronizacji
może usunąć również oczekiwanie po obu stronach wywołania.

## 6. Zgodność jako warunek szybkiej ścieżki

### DirectDraw, GDI i D3D

W 6046 przy `B00BC43C` i `B00BC78F` format dla `2124h` zależy od tablicy
`B010D0FC` indeksowanej przez bpp podzielone przez osiem. Kody dla 8, 16,
24 i 32 bpp wynoszą kolejno 0, 1, 0, 2. W 24 bpp współrzędna X i szerokość
są osobno przeliczane na bajty. To daje konkretny punkt zaczepienia dla gier
8-bitowych i pulpitu 32-bitowego. Zacząć od kopii 1:1 i wypełnień, potem
klucze, zakresy, nakładanie i ROP. W `hal/newhal.c` zmiana samego
`surf_reg` nie wystarczy. `impl_blt` ma wpisany format 16 bpp, maskowanie
koloru i powielanie klucza. Nawet przy równym bpp rozróżniać maski 555/565,
alfę i zgodność palet. Przy nietypowych formatach, nakładkach, FourCC,
skalowaniu i niepewnym kierunku kopii zachować obsługę oryginału.

W `impl_lock` przy zajętej powierzchni jest czekanie bez lokalnego
rozróżnienia DONOTWAIT. `new_quiesce` gubi błąd `eng_drain`,
`new_yield_icd` po przekroczeniu czasu zapisuje zmianę właściciela,
a `impl_blt` po niepowodzeniu `eng_ready` może oddać układ oryginałowi.
Rozdzielić trzy wyniki. Zajętość w trybie nieblokującym ma wrócić do
wywołującego, dozwolone czekanie może zakończyć się sukcesem, a przekroczenie
limitu wymaga zatrzymania kolejnych zapisów i odzyskania znanego stanu.
Prześledzić, które flagi Win98 obsługuje runtime, a które dochodzą do HAL.
Punktem odniesienia jest efekt widoczny przez
[Lock](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-lock)
i [Blt](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-blt).

E1 ustawia +284 kontekstu w oknie jak dla pełnego ekranu. To wartościowa
wskazówka diagnostyczna, lecz pole zmienia jednocześnie bariery i odtwarzanie
stanu. Zachować przełącznik do wyjaśnienia przejść między dwoma kontekstami,
GDI, przesunięciem okna, zmianą celu i utratą powierzchni. Oryginalny HAL
powinien prowadzić cały stan swojego kontekstu. Własny DP2 ma sens, gdy
można przejąć komplet jego zależności, obsłużyć błędy, opkody i poprawny
offset wznowienia zgodnie z kontraktem
[DrawPrimitives2](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/nc-d3dhal-lpd3dhal_drawprimitives2cb).
Oddanie oryginałowi połowy strumienia po zmianie stanu tylko we własnej kopii
grozi rysowaniem z innymi teksturami lub maskami. Optymalizować zamknięte
partie, których pełną semantykę znamy.

### Prezentacja i synchronizacja OpenGL

- [glFinish](https://learn.microsoft.com/en-us/windows/win32/opengl/glfinish)
  wymaga ukończenia pracy. [glFlush](https://learn.microsoft.com/en-us/windows/win32/opengl/glflush)
  wymaga postępu w skończonym czasie także wtedy, gdy program już nigdy
  nie wywoła SwapBuffers. W `gl/hwtri.c` opcja `lazyfinish` w obu przypadkach
  próbuje uruchomić listę na wolnym GPU. Warto wydzielić poprawne
  asynchroniczne Flush. Gdy układ jest zajęty, przekazać zamkniętą partię
  do istniejącego mechanizmu wątku z `gl/hw.c` albo wysłać synchronicznie.
  Finish musi również dołączyć do pracy już przekazanej wątkowi.
- `gl/surf.c:present_list` po niepowodzeniu przy dalszym prostokącie może
  zwrócić sukces z brakującą częścią okna. Przed emisją sprawdzić cały region
  i zarezerwować miejsce. Po częściowej emisji najpierw ustalić wynik
  wysłanej pracy i ważność regionu. Przy zmianie położenia lub zasłonięciu
  nie używać starej listy prostokątów do opóźnionego zapisu na pulpit.
- W pełnym ekranie zachować Flip wyłącznie przy spełnionych warunkach przejęcia
  obrazu i powrotu do GDI. Sprawdzić wymagania zachowania zawartości bufora
  po zamianie. W [09](09-wydajnosc-opengl-16bpp.md) bez `lazyfinish`
  usunięcie kopii w próbie diagnostycznej zmieniło 23,4 na 23,7 FPS.
  Szacunek 5,6 ms dotyczył pracy przy zajętym GPU. Nie jest to obietnica
  5,6 ms zysku przy prawidłowym Finish.

### Gdy ogranicza nas samo wypełnianie

W scenach 3D rozważyć **usuwanie całych niepotrzebnych operacji** przed
budową listy. Przykładowo dwa kolejne Clear tego samego obszaru można
zredukować do ostatniego dla kanałów całkowicie zastąpionych, jeśli nikt
nie mógł zobaczyć pierwszego wyniku. Dotyczy też własnych serii nieprzezroczystych
kopii 2D do prywatnego bufora. Wykluczyć odczyt jako źródło, aliasy, maski,
klucze, zależność ROP od celu, Z, stencil, odczyt CPU i zmianę właściciela.
Bezpieczniejsza pierwsza wersja obejmuje wyłącznie sąsiednie operacje.
Nie opóźniać dotychczasowego `earlyclear`, gdy GPU jest wolny.

Druga możliwość to zachowawcze odrzucanie dużych zasłoniętych grup
w CPU. [Masked Software Occlusion Culling](https://fileadmin.cs.lth.se/graphics/research/papers/2016/culling/)
pokazuje metodę wykorzystującą hierarchię głębokości. Na Pentium III bez
współczesnego SIMD koszt może przekroczyć oszczędność. Sterownik widzi też
mniej informacji o obiektach niż silnik gry. Rozważać tylko duże serie
przy dowodzie pełnego pokrycia i ścisłej przewadze głębokości z marginesem
na Z16 i reguły krawędzi. Wykluczyć efekty uboczne, remisy, zmiany maski,
szablon i przezroczyste przesłony. W pierwszej kolejności wykorzystać
istniejącą wiedzę o pustych obszarach tekstur przy zachowaniu filtra i LOD.
Pełny prepass Z i powtórzenie całej geometrii dla każdego kafla dodają
pracę dokładnie tam, gdzie brakuje przepustowości.

## 7. Kolejność decyzji

| Priorytet | Co zrobić | Po czym poznać korzyść w przyszłości |
|---|---|---|
| 0 | Rozdzielić własność zakresu, silnika i obrazu. Uszczelnić timeouty, prezentację i Flush/Finish | Dwa procesy GL, GL z D3D, GDI, utrata powierzchni, Alt+Tab i powrót z DOS bez błędów oraz martwych oczekiwań |
| 1 | Zachować N1 i D3D oryginału. Obsłużyć 8/32-bitowe kopie i wypełnienia, bezpieczne stany GL i cel XRGB | Więcej działających aplikacji, mniej przejść do oryginału i swrast, poprawne palety, maski, Lock i Flip |
| 2 | Aktualizować wycinki, wersjonować dynamiczne tekstury, rozdzielić VRAM i AGP | Mniej bajtów i przestojów przy aktualizacji, mniej wyrzuceń i ponownych ładowań przy presji na 16 MiB |
| 3 | ARGB i pbuffer w VRAM, P8, krótkie rekordy i bloki stanu | Mniej odczytów CPU, mniej poleceń, poprawne kopie częściowe i przełączanie banków |
| 4 | Rozważyć wariant ICD z samym fabrycznym HAL-em, następnie selektywne ASM lub własny D3D | Uproszczona instalacja albo mierzalny zysk na ścieżce krytycznej przy zachowaniu pełnej zgodności |

Przyszłe porównania rozdzielić na gry 8-bitowe, DirectDraw z kluczami i
częstym Lock, D3D z dużą liczbą zmian stanu, GL z małymi partiami, GL
ograniczone przez wypełnianie, pbuffer, programy okienkowe i obciążenie
przekraczające VRAM. Osobno raportować poprawność, opóźnienie wejścia,
medianę i p95/p99 czasu klatki, czas czekania CPU, bajty aktualizacji i liczbę
przejść do ścieżki programowej. Punkty odniesienia to oryginał i obecny
sterownik w trybie zgodnym, z taką samą jakością, synchronizacją i głębią.
Wyniki opcji naruszających semantykę API trzymać oddzielnie.
