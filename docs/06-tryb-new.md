# Tryb `new`: projekt własnego HAL-a na oryginalnym sterowniku

Stan z 12.12.2026. Podstawa: analiza kodu (`docs/03`) i pomiary na Tecrze (`docs/05`). Pewność wniosków jak w pozostałych dokumentach: pewne / prawdopodobne / do sprawdzenia na sprzęcie.

## Cel i zasada

Tryb `new` pośrednika (`hal/proxy.c`, `C:\TRIDTEST\HAL.INI`: `mode=new`) zastępuje po kolei te callbacki oryginalnego HAL-a, które sterują układem. Resztę dalej robi oryginał:

| Zostaje w oryginale | Przechodzi do naszego kodu |
| --- | --- |
| `DriverInit`: wypełnienie G (w tym G+0x10D), przydział AGP przez mini-VDD (IOCTL 0x8002), budowa `DDHALINFO` i tabel callbacków | Blt, Lock, GetBltStatus, Flip, GetFlipStatus (etap N1) |
| sterty pamięci karty i AGP, CreateSurface, CanCreateSurface, DestroySurface, CreateSurfaceEx, GetAvailDriverMemory | własny pierścień list komend (etap N2) |
| caps, formaty tekstur, `GetDriverInfo` | ContextCreate, ContextDestroy, `DrawPrimitives2` i reszta Direct3D (etap N3) |
| nakładki (overlay), kursor, `.drv` i mini-VDD bez zmian | |

Zasady:

1. **Kod własny.** Implementujemy z opisów rejestrów i zachowania w `docs/03`, pisanych naszymi słowami. Kod Tridenta nie trafia do repozytorium w żadnej postaci (zasady w CLAUDE.md).
2. **Każdy krok mierzymy względem oryginału.** Tryb `new` dziedziczy opakowania z trybu `measure`: te same liczniki (`tecractl.py stats`) i zdarzenia (`watch`, `calls`, `trace`). Tym samym programem (`DDTEST`, `D3DBENCH`) porównujemy czasy i zrzuty z oryginałem.
3. **Każdą podmianę da się wyłączyć bez przebudowy.** W `HAL.INI` będzie sekcja `[new]` z przełącznikiem dla każdej grupy (np. `blt=1`, `lock=1`, `flip=1`). Przełącznik ustawiony na 0 przywraca opakowany oryginał, a wszystkie na 0 dają tryb `measure`. Pozwala to szukać przyczyny zawieszenia po kolei, bez kompilacji.
4. **Zależność od wnętrza oryginału jest przejściowa i sprawdzana.** Etapy N1 i N2 muszą wiedzieć, kiedy oryginał pracuje z układem, więc czytają kilka jego zmiennych pod stałymi adresami. Przed włączeniem trybu `new` pośrednik porównuje rozmiar obrazu i znacznik czasu z nagłówka PE załadowanego `tri9910o.dll` z wersją 6.50.6046 z pakietu Toshiby. Przy niezgodności pracuje jak `measure` i zapisuje to w logu. Po etapie N3 ta zależność znika: oryginał nie dotyka już układu po `DriverInit`.
5. **Czego nie umiemy, to oddajemy oryginałowi,** ale dopiero po skończeniu naszej pracy na układzie (punkt „Jeden właściciel silnika” niżej). Dotyczy to np. Blt z rozciąganiem, ROP innych niż kopia i wypełnienie, powierzchni z FourCC i kopii z pamięci systemowej.

## Co oryginał robi dziś (podstawa projektu)

Uzupełnia `docs/03` o szczegóły potrzebne do podmiany. Adresy dotyczą HAL-a 6.50.6046.

**Tryb pracy.** Wybór list komend wymaga przydziału AGP (G+0x5A bit 8), wyłączonego `AGPCmdListOff` (G+0x56 bit 18) i zgaszonych bitów 7 i 29 w G+0x5A. Bit 7 jest związany z kompensacją ruchu. Odpowiednik bitu 29 w 6077 ustawia ICD przy przejęciu list ([13](13-architektura-i-wydajnosc.md)). Na Tecrze pomiary potwierdziły trwający transfer w 0x2370.

**Blt (0xB00BBD90).**

- Obsługuje wypełnienie kolorem (`DDBLT_COLORFILL`, `DDBLT_DEPTHFILL`) i kopię z ROP (`DDBLT_ROP`), w tym z kluczem koloru źródła i celu (`DDBLT_KEYSRCOVERRIDE`, `DDBLT_KEYDESTOVERRIDE`). Inne przypadki zwraca jako „nie obsłużone” (pewne).
- Kopię z pamięci systemowej do pamięci karty robi osobna funkcja (0xB00BBB30), po pełnym opróżnieniu potoku.
- Rozmiar bierze z prostokąta celu, więc rozciągania nie robi (pewne).
- **W trybie listy wpisuje rejestry silnika 2D do bieżącego bufora listy jako pakiety zapisu**, zamiast programować je przez MMIO (pewne). Poprawia to wcześniejszy opis w `docs/03`.
- Bez kontekstu D3D, a także z kontekstem w oknie (pole +0x284 = 0), po każdym blicie zamyka bufor. Kolejny bufor uruchamia dopiero wtedy, gdy skończył się transfer poprzedniego, i przedtem czeka na bezczynność układu (0xB00BE9A4). W praktyce w locie jest najwyżej jeden blit, a CPU czeka na poprzedni (pewne co do kodu, zgodne z pomiarem `DDTEST`: callback trwa tyle, ile blit).
- Z kontekstem w oknie przed blitem dodatkowo opróżnia cały potok, chyba że blit używa klucza koloru (pewne).
- **Kodowanie** (pewne co do kodu):
  - 0x2150 i 0x2154 kodują offset od początku framebuffera (G+0x20) / 16 i pitch / 16 << 22. Powierzchnie w opcjonalnym obszarze „dual port” (przy G+0x5E bit 3, adres ≥ G+0x10D) mają offset liczony od G+0x10D i dodatkowe bity w 0x2128 (bity 0–1 dla kopii, wartość 3 dla wypełnienia).
  - 0x2128: bazowo 4; 0x1000 to klucz źródła (wartość w 0x2130), 0x10000 klucz celu (wartość w 0x2134), 0x4000 wypełnienie.
  - 0x2124: bajt 0 = 1 dla kopii, 2 dla wypełnienia; bajt 1 = kod formatu z tablicy według bpp; bajt 3 = ROP (z `dwROP` kopia, 0xF0 dla wypełnienia); bit 16 i bit 17 zależą od ustawień globalnych.
  - Kolor wypełnienia trafia do 0x2158, a 0x215C dostaje 0xFFFF.
  - Przy 24 bpp współrzędne X i szerokość są mnożone przez 3.
- **Bitów kierunku przy nakładających się prostokątach oryginał nie ustawia** (pewne co do kodu). Albo układ wybiera kierunek sam, albo kopia w obrębie jednej powierzchni ze złym kierunkiem psuje obraz. Do sprawdzenia na sprzęcie (test w `DDTEST`).
- **Dodatkowe blity 1×1.** Po wypełnieniu oryginał zawsze powtarza komendę dwa razy z rozmiarem 1×1, a po kopii robi to tylko, gdy istnieje kontekst D3D (pewne co do kodu). To prawdopodobnie obejście błędu potoku. Czy jest potrzebne bez D3D, do sprawdzenia na sprzęcie.
- Na czas pracy ustawia bajt G+0x88 na 0xFF. Gdy G+0x56 bit 0 (Windows w tle) albo bit 10 (pamięć VGA u DOS-a), Blt nic nie robi i zwraca „obsłużone, DD_OK”.

**Lock (0xB00B405E).**

- G+0x56 bit 0 daje `DDERR_SURFACELOST`, a G+0x56 bit 10 `DDERR_WASSTILLDRAWING`.
- Potem zawsze opróżnia potok, bez względu na powierzchnię:
  - w trybie listy: zamknięcie, uruchomienie zaległych buforów, dwa razy czekanie na bezczynność, na koniec czekanie na 0x2120 bit 2;
  - w trybie MMIO: czekanie na 0x2800 bit 31, potem bit 0.
- Sprawdza też oczekujący Flip blokowanej powierzchni.
- Zwraca „nie obsłużone”, a adres wylicza DirectDraw.
- Wyjątek: flaga programu bit 0 z tablicy ustawień (`docs/03`, ContextCreate). Z nią Lock wraca od razu.

**GetBltStatus (0xB00B3F5E).** W trybie listy zawsze odpowiada „gotowe”, chyba że oczekuje Flip tej powierzchni. Układu przy tym nie sprawdza (pewne). W trybie MMIO pyta o 0x2370 bit 8 i 0x2800.

**Flip (0xB00B3A3E) i początek obrazu (pewne co do kodu).**

- Początek obrazu ustawia rejestr 0x216C: offset w bajtach, wyrównany do 4, z bitami 25 i 26 (wartość | 0x06000000). Rejestr jest zapisywany przez MMIO albo pakietem w liście.
- Z kontekstem D3D Flip idzie inaczej: 0x216C dostaje 0x02000000, a adres trafia do ukrytego rejestru 0x2F10 (po odblokowaniu przez 0x2FFC).
- `DDFLIP_NOVSYNC` ustawia G+0x56 bit 14 i bit 2 rejestru indeksowanego 0x51.
- Oryginał zapisuje oczekujący Flip w tablicy urządzenia (stara i nowa powierzchnia). Za zakończony uznaje go, gdy 0x2120 bit 2 = 1.
- Mini-VDD przed przejściem do VGA wpisuje 0x216C = 0x04000000 i czeka na ten sam bit.
- **Wniosek o 0x2120 bit 2** (prawdopodobne): bit 2 = 1 znaczy, że nie czeka żadna zmiana początku obrazu. Nie jest to ogólna gotowość silnika, jak sugerował dotychczasowy opis.
- Uruchomienie każdej listy (0xB00BE75E) czeka na ten bit. To kandydat na wyjaśnienie, dlaczego Lock tekstury w `D3DBENCH` kończy się równo z odświeżaniem: Lock uruchamia zaległe listy, a każda czeka na wykonanie poprzedniego Flipa. Do sprawdzenia własnym Flipem.

**ContextDestroy (0xB00BF5B0)** opróżnia cały pierścień (zamknięcie, uruchomienie zaległych, czekanie na bezczynność) i zeruje wskaźnik bieżącego kontekstu (pewne). **DestroySurface (0xB00B32DE)** zamyka bieżący bufor i uruchamia go, jeśli transfer stoi (pewne).

## Jeden właściciel silnika

Silnik 2D/3D i jednostka list komend są wspólne dla trzech programów: GDI (`trid9910.drv`), oryginalnego HAL-a i naszego kodu. Zapisy rejestrów przeplecione z dwóch źródeł psują operację albo zawieszają układ. Zasady:

1. **GDI.** Gdy istnieje obiekt DirectDraw, `.drv` przed każdą operacją czeka na koniec transferu listy i bezczynność silników (`docs/03`, pewne). Wystarczy więc, że nasz callback kończy programowanie rejestrów przed powrotem. Operacja może się wykonywać dalej, ale żaden zapis nie zostaje w połowie. Nie uruchamiamy list poza callbackami, np. z timera, tak jak oryginał. Pomiar 13.12.2026 (`W16TEST`, licznik w pośredniku, `docs/07`, „G2”): wszystkie callbacki silnika (DrawPrimitives2, Blt, Flip, Lock, Unlock, ContextCreate, ContextDestroy, GetBltStatus) runtime woła pod Win16Mutex, tak jak GDI działa pod nią zawsze. Bez niej przyszło tylko CreateSurfaceEx (42 razy), które nie dotyka układu (pewne). Win16Mutex jest więc faktyczną blokadą silnika: GDI i callbacki HAL-a nigdy nie piszą do rejestrów równocześnie, a kto dotyka układu poza callbackami (ICD OpenGL), musi ją wziąć.
2. **Oryginał** jest właścicielem silnika, dopóki istnieje jego kontekst D3D (etapy N1 i N2):
   - Opakowanie ContextCreate przed wywołaniem oryginału czeka na bezczynność naszej pracy.
   - Po ostatnim ContextDestroy pierścień oryginału jest pusty (wyżej), więc silnik wraca do nas.
   - Liczbę kontekstów liczymy we własnych opakowaniach ContextCreate i ContextDestroy, a nie ze zmiennej oryginału.
3. **Poza D3D oryginał pracuje przez MMIO, bez pierścienia.**
   - Problem: w trybie listy oryginał zostawia czasem zamknięty, ale nieuruchomiony bufor, np. po swoim Flipie albo Blt, którego nie obsługujemy, gdy trwa poprzedni transfer. Uruchomi go dopiero przy którymś z kolejnych swoich callbacków. Nasz blit przez MMIO wyprzedziłby wtedy jego pracę. Bez czytania wnętrza pierścienia nie da się tego wykryć.
   - Rozwiązanie: bit 18 pola G+0x56 (`AGPCmdListOff`). Oryginał sprawdza go na wejściu każdego callbacku silnika i przy zapalonym pracuje przez MMIO, synchronicznie (pewne co do kodu). `.drv` czyta ten bit tylko przy budowie `DDHALINFO`, razem z `VertexBufEnable` (pewne). Gdy bit zgaśnie, oryginał przy pierwszym callbacku zakłada pierścień od nowa (0xB00BE56E). To czysto programowe ustawienie wskaźników na pierwszy bufor, bez dostępu do układu (pewne), więc wolno je robić tylko przy pustym pierścieniu.
   - Zasada: gdy nie ma kontekstu D3D, bit 18 jest zapalony. Opakowanie ContextCreate gasi go przed wywołaniem oryginału, a po ostatnim ContextDestroy (pierścień jest wtedy pusty) zapalamy go znowu. Jeśli oryginał zapalił bit sam przy `DriverInit` (brak AGP), nie ruszamy go wcale. Przed każdym ponownym `DriverInit` bit gasimy (inaczej oryginał pomija przydział AGP i zmniejsza liczbę buforów pierścienia, `docs/07`, G4), a przydział AGP z IOCTL 0x8002 zostaje ten sam przez całą sesję.
4. **Przed każdym callbackiem oryginału** czekamy na bezczynność silnika 2D, jeśli nasza operacja może jeszcze trwać. Oryginał w trybie MMIO czeka wprawdzie sam, ale w trybie listy przed uruchomieniem bufora patrzy tylko na bit 0 rejestru 0x2800, a ten nie mówi nic o silniku 2D (`ENGTEST`). Gdy nic nie zlecaliśmy, sprawdzenie kosztuje jeden odczyt zmiennej.
5. **Bajty stanu w G.** Na czas zapisu rejestrów ustawiamy G+0x88 = 0xFF, jak oryginał. Bez tego VDD mógłby przełączyć ekran na DOS w połowie zapisu. G+0x56 bit 0 i bit 10 sprawdzamy na wejściu każdego callbacku silnika, tak jak oryginał.
6. **Czekanie z limitem i odzyskiwanie.**
   - Każda pętla czekania ma limit czasu (rząd 100 ms) zamiast liczby odczytów.
   - Po przekroczeniu resetujemy silnik przez ukryte rejestry 0x2F40–0x2F50, po odblokowaniu 0x2FFC (sekwencja w `docs/03`), i zapisujemy zdarzenie.
   - Oryginał po 5 mln odczytów czeka do 7 s (`docs/05`).

## Etapy

### N0: szkielet trybu `new`

- Odczyt `mode=new` i sekcji `[new]` z `HAL.INI`.
- Kontrola wersji oryginału.
- Tablica podmian obok opakowań `measure`: slot ma wskaźnik na oryginał i opcjonalnie na naszą funkcję.
- Dostęp do G i MMIO, czekanie z limitem, reset, zdarzenia.

Test: `new` ze wszystkimi przełącznikami na 0 daje te same wyniki co `measure`.

Stan (12.12.2026): zrobione (`hal/newhal.c`), na Tecrze te same czasy co oryginał (`docs/05`). Reset silnika po przekroczeniu limitu jeszcze nie: najpierw trzeba opisać własnymi słowami stałe dla 0x2F40–0x2F50. Do tego czasu limit kończy się zdarzeniem `TRIDEV_T_TIMEOUT` i oddaniem wywołania oryginałowi.

### N1: 2D przez MMIO, bez kontekstu D3D

**Zakres.** Blt (wypełnienie, kopia SRCCOPY, kopia z kluczem źródła i celu), Lock, GetBltStatus, Flip, GetFlipStatus. Wszystko pozostałe idzie do oryginału, i wszystko w ogóle, gdy istnieje kontekst D3D.

**Zasada pracy.** Asynchronicznie przez MMIO, bez list komend:

- Blt zapisuje rejestry i komendę, po czym od razu wraca.
- Przed zapisem następnej operacji czeka na bezczynność silnika 2D (0x2800 bit 31). W locie jest więc najwyżej jedna operacja, ale CPU nie czeka na jej koniec, tylko wraca do programu.
- Prowadzimy zbiór powierzchni zapisanych lub czytanych od ostatniej zaobserwowanej bezczynności.
- Lock czeka tylko wtedy, gdy blokowana powierzchnia jest w tym zbiorze, a układ jeszcze pracuje.
- GetBltStatus odpowiada zgodnie z prawdą, nie stałym „gotowe”.
- Flip zapisuje 0x216C i zapamiętuje oczekiwanie. GetFlipStatus i Lock powierzchni objętej Flipem patrzą na 0x2120 bit 2.
- NOVSYNC: oryginał przełącza bit 2 rejestru CRTC 0x51 (indeks 0x3D4, dane 0x3D5, przez lustro portów VGA w MMIO, gdy G+0x62 bit 26, albo przez porty; pewne co do kodu). `ENGTEST` h: z tym bitem nowy początek obrazu wchodzi po ok. 94 µs zamiast przy odświeżeniu (pewne).

**Stan N1a (12.12.2026):** zrobione i sprawdzone na Tecrze (`docs/05`): Lock 1,9 µs zamiast 17 µs, praca CPU między blitami chowa się za pracą układu (316 → 157 µs w teście 6), obraz bez błędów, `D3DBENCH` bez zmian i ze zrzutami identycznymi z oryginałem. Unlock oryginału wołamy bez czekania na naszą operację, bo układu nie dotyka (obsługuje tylko powierzchnie FourCC kompensacji ruchu).

**Kolejność w etapie:** N1a to Blt, Lock i GetBltStatus, sprawdzane `DDTEST`, z Flipem nadal w oryginale. Lock sprawdza wtedy oczekujący Flip oryginału po 0x2120 bit 2, co przy oryginale w trybie MMIO jest dokładne. N1b to Flip i GetFlipStatus z pełnoekranowym testem 2D.

**Stan N1b (12.12.2026):** zrobione i sprawdzone na Tecrze (`docs/05`, `FLIPTEST`):

- **Flip** zapisuje 0x216C i wraca. Przesunięcie okna (panning) przenosi z bieżącego 0x216C. Przy oczekującej poprzedniej zmianie zwraca `DDERR_WASSTILLDRAWING` (ponawia runtime). `DDFLIP_NOVSYNC` przełącza CR51 bit 2 i G+0x56 bit 14, tak jak oryginał, więc oryginał po utworzeniu kontekstu D3D zastaje spójny stan. Do oryginału idą: nakładki, FourCC, flagi spoza `WAIT`/`NOVSYNC`/`DONOTWAIT`, inna ścieżka ekranu (G+0x62 & 0xC) i Flip w trakcie pełnoekranowego DOS-a.
- **Przed Flipem** czeka na naszą operację na buforze, który ma wejść na ekran. Bez tego obraz z niedokończonym blitem mógłby się pokazać przy Flipie bez vsync.
- **GetFlipStatus** patrzy na 0x2120 bit 2. Przy `DDGFS_CANFLIP` odpowiada „jeszcze rysuje” także wtedy, gdy pracuje silnik 2D, jak oryginał.
- **Blt** do bufora zdejmowanego z ekranu czeka na wejście zmiany (bez `DDBLT_WAIT` zwraca `DDERR_WASSTILLDRAWING`). Przy Flipie oryginału (grupa `flip` wyłączona) czeka tak każdy bufor łańcucha. Tego brakowało w N1a: przy Flipie oryginału nasz Blt rysował do bufora, który był jeszcze na ekranie (poprawione).
- **Wynik:** klatka 2D bez vsync (wypełnienie 640×480 i 50 sprite'ów 32×32) trwa 1709 µs zamiast 2210 µs w oryginale. Sam Flip kosztuje tyle samo co w oryginale, bo ogranicza go układ: przy vsync odświeżanie, bez vsync ok. 90 µs na przyjęcie nowego początku. `DDTEST` i `D3DBENCH` bez zmian, zrzuty identyczne z oryginałem.
- **Do zapamiętania na N2:** mały blit (32×32) zajmuje układ ok. 8 µs, a nasz kod ok. 1,8 µs. Przy wielu małych blitach procesor czeka więc głównie na układ. Pierścień list zwolni procesor, ale pracy układu nie skróci (prawdopodobne).

**Klucz koloru (12.12.2026):** Blt robi też kopię z kluczem źródła i celu, z tym samym kodowaniem co oryginał (0x2130 i 0x2134, bity 0x1000 i 0x10000 w 0x2128, wartość powielona w obu połówkach, tylko dolna granica). Poprawność obu kluczy sprawdzona odczytem, klatka 2D ze sprite'ami z kluczem 1665 µs zamiast 2096 µs (`docs/05`). Zakres N1 jest tym zamknięty. Do oryginału idą nadal: inne ROP-y, `DDBLT_DEPTHFILL`, rozciąganie, przycinanie (`IsClipped`), kopie z pamięci systemowej i AGP, formaty inne niż 16 bpp RGB.

**Kolejka zapisów w pamięci karty (12.12.2026):** układ ma kolejkę zapisów rejestrów w pamięci karty (0x2F00–0x2F08, włącznik 0x2C04 bit 22, `docs/03`). `.drv` używa jej dla GDI, gdy nie ma DirectDraw, i wyłącza przy tworzeniu obiektu DirectDraw. Nasz Blt włącza ją z powrotem (grupa `queue`, `HAL.INI`):

- **Włączenie:** przy pierwszym Blt, który zastaje bezczynny silnik, gdy nie ma kontekstu D3D, nie świeci `PCICmdListOff` (G+0x56 bit 17), a obszar `.drv` (DGROUP:0x2D55) jest niezerowy, wyrównany do 16 B, mieści się w pamięci karty i leży za obrazem ekranu. Wtedy wpisujemy 0x2F00–0x2F08 jak `.drv` i zapalamy bit 22.
- **Zapis bez czekania:** gdy coś jest w locie, kolejka włączona, a łączny koszt w kolejce nie przekroczy budżetu, Blt zapisuje rejestry od razu. Koszt to piksele (kopie razy 3) plus stały narzut 2600 na operację, budżet 4 mln, czyli ok. 10 ms pracy układu. Bez budżetu kolejka przyjęła ok. 0,5 s pracy i czekanie na koniec przekraczało limit 200 ms.
- **Czekanie:** silnik jest wolny, gdy 0x2120 nie ma bitów 5 i 7, a 0x2800 ma bit 31. Opróżnienie czeka najpierw na bit 5, potem na bit 31. Zbiór zajętych powierzchni trzyma do 8 pozycji, potem uznaje za zajęte wszystkie.
- **Wyłączenie:** przy pierwszym ContextCreate, po opróżnieniu, gasimy bit 22. Stan D3D i tak zapisuje cały 0x2C04, a oryginał pod D3D zakłada brak kolejki.
- **Wynik:** wywołanie Blt 1,1–1,2 µs zamiast 8–9 µs, klatka 2D z 1 ms pracy CPU 1663 µs zamiast 2778 µs bez kolejki i 3327 µs w oryginale (`docs/05`).
- **Ryzyka (do sprawdzenia na sprzęcie):** `.drv` przy tworzeniu obiektu DirectDraw czeka na wzorzec bezczynności 0x2800 i gasi kolejkę; jeśli wzorzec mignie w trakcie pracy kolejki, może ją wyłączyć z naszymi zapisami w środku. Dostępy silnika DIB do pamięci karty też czekają tylko na 0x2800. Przełączenie na pełnoekranowy DOS w trakcie opróżniania kolejki jest tak samo narażone jak GDI `.drv` bez DirectDraw. W razie kłopotów grupę wyłącza `tecractl.py hal-new --off queue`.

**Pytania tego etapu i odpowiedzi z `ENGTEST`** (12.12.2026, szczegóły w `docs/05`):

1. *Czy silnik 2D przyjmuje zapisy w trakcie pracy i który bit mówi „skończył”?* Bit 31 rejestru 0x2800 to bezczynność silnika 2D: gaśnie na czas operacji i zapala się na jej końcu, a operacja zaprogramowana po nim wychodzi dobrze (pewne). Bit 0 przy operacji 2D się nie zmienia. Zapis w trakcie operacji działa przez kolejkę w pamięci karty (`ENGTEST` q, akapit wyżej); bez kolejki nie sprawdzałem, bo to grozi zawieszeniem.
2. *Kierunek kopii przy nakładaniu:* układ wybiera go sam, bez flag (pewne dla czterech kierunków).
3. *Blity 1×1:* bez kontekstu D3D zbędne (pewne dla 600 losowych operacji).
4. *0x2120 bit 2 po zapisie 0x216C:* gaśnie od razu i wraca przy najbliższym odświeżeniu (pewne).

Z ustawień Tecry (G+0x5E = 0x74E0) słowo komendy ma bit 16, a nie ma bitu 17; kod formatu dla 16 bpp to 1.

**Testy.**

- `DDTEST` z obecnymi testami. Dochodzą nowe:
  - `overlap`: blit i praca CPU na zmianę, pokazuje zysk z równoległości;
  - `scroll`: kopia w obrębie jednej powierzchni w obu kierunkach;
  - `ckey`: klucz koloru (zrobione: `DDTEST` 9–11, `FLIPTEST` 8);
  - `flip`: pełny ekran z łańcuchem powierzchni (zrobione jako osobny `FLIPTEST`, N1b).
- Zrzuty z trybu `new` porównane bajt w bajt ze zrzutami oryginału.
- Ręcznie: przesuwanie okien nad oknem testu i przełączenie na pełnoekranowy DOS w trakcie (Alt+Enter).

**Spodziewany zysk.**

- Blt w callbacku: kilka µs zamiast czasu wykonania blitu (dziś 162–497 µs dla 256×256).
- Lock powierzchni nieużywanej przez układ: poniżej 1 µs zamiast 15 µs.
- Przepustowość w ciasnej pętli bez zmian, bo ogranicza ją sam układ.

Zysk widać tam, gdzie program między blitami liczy coś na CPU, czyli w grach 2D (test `overlap`).

### N2: własny pierścień list komend

**Po co.** Wiele blitów i Flip w jednej liście, kolejka bez czekania na bezczynność przy każdym uruchomieniu oraz ogrodzenia (fence) dla Lock. Dla 2D bez D3D głęboką kolejkę daje już kolejka zapisów w pamięci karty (N1), więc listy są potrzebne głównie pod D3D (N3): tam jest ich ścieżka danych, a kolejki oryginał pod D3D nie używa.

**Pierścień oryginału** (HAL 6.50.6046, z kodu, do potwierdzenia na Tecrze): tablica opisów buforów po 0x18 B (adres AGP, początek liniowy, koniec zapisanej części, znacznik gotowości, koniec pojemności, następny), osobne wskaźniki bufora zapisywanego i bufora do uruchomienia oraz bieżący wskaźnik zapisu. Zamknięcie bufora dopełnia go NOP-ami do 16 B. Uruchomienie czeka na 0x2120 bit 2 (chyba że flagi mówią inaczej), wpisuje 0x236C, 0x234C, 0x2350, 0x2354 = 0 i 0x2368 = 0xA0001, i zapala G+0x56 bit 20. HAL wpisuje też do G+0xDD…+0xF1 wskaźnik na swój stan, początek i koniec obszaru liniowego oraz adres AGP.

**Pamięć.**

- Bufory AGP list przydziela oryginał w `DriverInit` (5 × 3 MB albo 4 × 2 MB, `docs/03`).
- Gdy oryginał nie ma kontekstu D3D, jego pierścień jest pusty, więc możemy pisać w te same bufory.
- Przed oddaniem silnika (ContextCreate) czekamy, aż nasze listy się wykonają.
- Adresy buforów (liniowy i AGP dla 0x2350) czytamy z danych oryginału (pewne, `LISTTEST`, blok `TridHalIcd` w `docs/07`): na Tecrze 4 bufory po 3 MB, start 0xA0001. Z tych buforów korzysta już ICD OpenGL (protokół `owner`, `hal/tridicd.h`): HAL na wejściu każdego callbacku czeka na jego listy.

**Pytania do sprawdzenia na sprzęcie** (rozstrzygają, ile kolejki da się zbudować):

1. Czy wolno uruchomić następną listę, gdy skończył się transfer poprzedniej (0x2370 bit 8 = 0), ale silnik jeszcze pracuje? Oryginał zawsze czeka na bezczynność.
2. Czy jednostka list ma skok albo łańcuch buforów?
3. Czy istnieje rejestr, który lista może zapisać, a CPU odczytać (licznik ogrodzeń)?
4. Czy pakiet zapisu 0x216C w liście wstrzymuje ją do odświeżenia?

### N3: własny Direct3D

**Zakres.** ContextCreate i ContextDestroy, `DrawPrimitives2` (stan, tekstury, prymitywy, Clear) oraz callbacki tekstur. Caps i formaty na początek zostają takie jak w oryginale. Od tego etapu oryginał nie dotyka silnika po `DriverInit`, a nasz pierścień ma dla siebie cały obszar list.

**Kolejność w etapie.**

1. Wierzchołki przekształcone (TL) i podstawowy stan: testy `tris`, `itris`, `fill` z `D3DBENCH`.
2. Tekstury: `filltex`, `texlock`, `state`.
3. Pozostałe stany według mapy rejestrów cieniowych (`tools/regmap.py`).
4. Praca w oknie bez opróżniania potoku przy Clear i EndScene (`docs/03`, punkt 8).
5. Limit kolejki 2–3 klatek zamiast 4 (`docs/03`, punkt 10).
6. Pobieranie wierzchołków przez układ, zaprojektowane od nowa (punkt 3).

**Najpierw trzeba rozpisać:** rejestry tekstur i kombinerów 0x2D00–0x2DD8 oraz bity formatu wierzchołka (CLAUDE.md, następne kroki, punkt 1).

### Eksperyment E1 przed N3: praca w oknie bez opróżniania

Tani eksperyment za przełącznikiem w `HAL.INI` (`[new] e1=1`, `tecractl.py hal-new --e1`; jedyny przełącznik domyślnie wyłączony). Po ContextCreate oryginału ustawiamy kontekstowi w oknie pole +0x284 = 1, jak dla pełnego ekranu. Pokaże dwie rzeczy:

- ile daje praca w oknie bez czekania (dziś `tris` 8,0 ms w oknie, 4,2 ms w pełnym ekranie);
- czy obraz zostaje poprawny, czyli czy to opróżnianie było potrzebne.

**Z kodu oryginału** (pewne): pole +0x284 = 1 wyłącza opróżnianie list w Clear, w EndScene i przed oraz po Blt na ekran, a BeginScene i `DrawPrimitives2` przestają wymuszać ponowne wysłanie stanu, dopóki rysuje ten sam kontekst. Blt na ekran idzie wtedy przez tę samą listę co rysowanie, więc kolejka zachowuje kolejność. Lock oryginału i każda operacja GDI przy obiekcie DirectDraw i tak czekają na koniec list.

**Wynik (12.12.2026, `docs/05`):** w oknie `tris` 6,7 ms zamiast 7,9 ms, `vb` 6,7 ms zamiast 9,7 ms, `state` 13,2 ms zamiast 14,9 ms. Zrzuty identyczne z oryginałem, okno na ekranie równe buforowi po każdym teście, GDI równolegle bez błędów. Pozostała różnica do pełnego ekranu (4,1 ms) to Blt 640×480 na ekran, ok. 2,3 ms pracy układu (prawdopodobne, z kosztu kopii w `DDTEST`).

**Do sprawdzenia przed włączeniem na stałe:** przełączenie na pełnoekranowy DOS i z powrotem w trakcie D3D w oknie. Bez wymuszonego wysłania stanu po powrocie mogą zostać złe rejestry 3D, jeśli zmiana trybu je wyzeruje. Oryginał w pełnym ekranie ma to samo założenie, ale tam aplikacja i tak odtwarza powierzchnie po utracie.

Docelowo (N3) to samo da nasz `DrawPrimitives2` bez opróżniania; do tego czasu E1 może zostać w hybrydzie.

### Diagnoza 3D przed N2 i N3 (13.12.2026)

Zapis list oryginału, koszt pakietów (`LISTTEST`) i warianty `D3DBENCH`, wyniki w `docs/05` („Diagnoza 3D”). Najważniejsze dla planu:

- **W pełnym ekranie oryginał jest blisko granic układu.** Trójkąty, wypełnianie, Z i tekstury kosztują tyle, ile pracy ma układ; paski i indeksy nie skracają czasu trójkątów 10×10, a zapis rejestru w liście kosztuje tylko pobranie dwóch słów (46 ns). Oryginał nie czeka w `DrawPrimitives2` ani w Clear, wysyła tylko zmienione grupy rejestrów i trzyma do 4 klatek w kolejce.
- **Dwie „straty” z wcześniejszych pomiarów były błędami testu** (poprawione w `docs/03` i `docs/05`): zmiana tekstury kosztuje 1,7–2,2 µs, nie 16 µs, a Lock tekstury przy D3D 0,2–0,8 ms na klatkę, nie 15 ms. W obu przypadkach czas zajmowały trójkąty z teksturą 256×256 zmniejszoną do 10×10 px bez mipmap (ok. 8 µs każdy).
- **Eksperyment E2** (Lock tekstury przy D3D bez czekania na 0x2120 bit 2, z opróżnieniem list funkcjami oryginału) nie zmienił czasów; kod usunięty.
- **Co zostaje dla własnego D3D (N3):** CPU w `DrawPrimitives2` (0,19 µs na trójkąt, ok. 15% czasu układu dla tych trójkątów), ok. 0,5 µs na zmianę tekstury, Lock czekający tylko na potrzebne bufory (do 0,8 ms na klatkę przy aplikacjach blokujących tekstury) i krótsza kolejka klatek (opóźnienie, nie przepustowość). Przy grach ograniczonych przez CPU (programowe T&L w runtime) to kilka procent; przepustowości układu N3 nie zwiększy.
- **Wniosek:** N2 i N3 nie dadzą dużego przyrostu w pełnoekranowym D3D. Duże różnice zostały tam, gdzie oryginał czeka albo nie ma przyspieszenia wcale: D3D w oknie (E1), 2D DirectDraw (N1, zrobione) i OpenGL, które w tym pakiecie działa wyłącznie programowo (`docs/03`).

## Kryteria przejścia do następnego etapu

- `DDTEST` i `D3DBENCH` (pełny ekran, okno, vsync) przechodzą, a czasy nie są gorsze od oryginału w żadnym teście.
- Zrzuty są identyczne ze zrzutami oryginału albo różnice są wyjaśnione.
- Pętla testów przez 4 minuty bez zawieszenia: GDISTRES razem z `DDTEST`, `FLIPTEST` i `D3DBENCH` w oknie i w pełnym ekranie, wszystkie testy poprawności bez błędów (N1 z kolejką spełnia, `docs/05`).
- Przełączanie na DOS i z powrotem w trakcie testu w oknie działa.
- Zawieszenie w trakcie prac nie wymaga nic poza wyłączeniem i włączeniem laptopa. Agent sam wraca do trybu `orig` (`docs/05`).

## Ryzyka

| Ryzyko | Co robimy |
| --- | --- |
| Nieznane znaczenie bitów 0x2800 i 0x2120 | pytania N1 rozstrzygamy na początku etapu, małymi testami w `DDTEST` |
| GDI i HAL równolegle (Win16Mutex) | rozstrzygnięte: callbacki silnika działają pod Win16Mutex jak GDI; poza callbackami (ICD) dostęp do układu tylko pod tą blokadą |
| Zależność od wnętrza oryginału w N1 i N2 | kontrola wersji, przejście do `measure` przy niezgodności; N3 ją usuwa |
| Bufory AGP oryginału w N2 | używamy ich tylko przy pustym pierścieniu oryginału; przed oddaniem silnika czekamy na nasze listy |
| Sprzętowe obejścia (blity 1×1, kolejność 2D i 3D) | zachowujemy je, dopóki test na Tecrze nie pokaże, że są zbędne |

## Vsync wyłączony na stałe (`[new] novsync`, 19.12.2026)

Użytkownik nie chce vsync. Wcześniej o vsync w pełnym ekranie decydowała aplikacja flagą
`DDFLIP_NOVSYNC` przy każdym Flipie; oryginał i nasz Flip ją honorują (bit 2 CR51), ustawienia
wymuszającego w sterowniku nie ma. Opcja `[new] novsync=1` (wymaga `flip=1`, domyślnie 0) dopisuje
`DDFLIP_NOVSYNC` do każdego Flipa na wejściu naszego callbacku, także gdy przy kontekście D3D
Flip robi oryginał. Na Tecrze włączona. `FLIPTEST` (testy 1–3): Flip, o który program prosi
z vsync, 21 µs zamiast ok. 16,4 ms; klatka 2D z vsync 1,5 ms zamiast 16,4 ms (pewne). Koszt:
rozdarcie obrazu; gry odmierzające tempo klatkami mogłyby chodzić za szybko.

**3DMark 2000 Pro** (build 340, `C:\Program Files\MadOnion.com\3DMark2000`), domyślny zestaw:
1024×768, kolor i tekstury 16 bit, potrójny bufor, Z 16 bit, wierzchołki na CPU (optymalizacje
Pentium III), tryb `new` przed `novsync`: **1668 punktów** (`work/results/3dm/new1.txt`, treść okien
wyniku zapisana przez `LOGWAIT -win successfully -dump … -close`). Zdarzenia CALL
(`tools/tecra/flipflags.py`) pokazały, że 3DMark sam woła Flip z `DDFLIP_NOVSYNC` (1612 z 1615
Flipów w ok. 100 s), więc vsync nie ograniczał wyniku. Wersja darmowa nie ma `/batchrun`; Pro ma
(plik `.brs` z kreatora), jeszcze nieużyte.

