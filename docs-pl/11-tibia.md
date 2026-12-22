# Tibia 7.72 na Tecrze (13.12.2026)

Klient z `C:\Program Files\Tibia` ma w `Tibia.cfg` ustawienie `Engine = 1` dla
OpenGL. Poprzednio było `Engine = 0`. Zmianę pliku należy robić przy zamkniętej grze.

## Dlaczego klient odrzucał OpenGL

W logu ICD widać udane utworzenie kontekstu okna, potem
`DrvGetProcAddress(wglGetExtensionsStringARB) = 00000000`. Klient sprawdza
`WGL_ARB_pbuffer` i `WGL_ARB_pixel_format` zarówno przy teście silnika, jak
i podczas inicjalizacji. Wymaga jednobuforowego formatu z co najmniej 24 bitami
RGB i 8 bitami alfa, z obsługą OpenGL przez ICD. Sam format pulpitu RGB565
nie spełnia tych wymagań.

## Pierwsze uruchomienie

`gl/pbuffer.c` udostępnia zapytanie o rozszerzenia WGL, wybór i odczyt formatów
oraz bufor poza ekranem. Ukryte okno z własnym DC pozwala przejść przez
systemowy opengl32.dll. Właściwy bufor RGBA8 bez Z tworzy Mesa w RAM.
`gl/swctx.c` pomija dla niego prezentację i sprzętowe rysowanie. Kontekst
okna nadal może korzystać z układu. Atrybut `WGL_FULL_ACCELERATION_ARB`
oznacza tu obsługę przez ICD. Rasteryzacja do RGBA8 jest programowa.

Test na pulpicie 16 bpp z `Engine = 1` i domyślnymi opcjami renderowania
potwierdził dwa udane `DrvShareLists` (próba i start), bufor 640×480,
okno 600×450 oraz powtarzające się przełączenia kontekstów po pojawieniu się
menu. Pierwsze przełączenie z bufora do okna zajęło ok. 50 s. W późniejszej
próbce kolejne powroty do okna dzieliło ok. 0,61 s. To czas między wpisami
`DrvSetContext`, bez pomiaru FPS w grze. Nie testowano logowania ani rozgrywki.

## Wydajność menu

W pierwszej wersji profil ICD pokazał średnio 632 ms na klatkę (149 klatek,
ok. 1,58 FPS). Z odstępów między przełączeniami kontekstów ok. 580 ms
przypadało na pbuffer. Tibia przechowuje obraz w teksturze RGBA8 o wymiarach
1024×512. Odtwarza ją w buforze 640×480, rysuje kolejne fragmenty, a potem
wywołuje `glCopyTexSubImage2D`. Już przy starcie robi to około 300 razy.

- `gl/swctx.c` przechwytuje w TNL prostokąty 1:1 z białym kolorem wierzchołków
  i teksturą ARGB8888. Dla całkowitych współrzędnych próbki trafiają w środki
  tekseli również przy GL_LINEAR. Kod ogranicza zapis do bufora, uwzględnia
  test alfa GREATER 0 i zamienia kanały R/B. Inne stany trafiają do swrast.
- `gl/hwtex.c` kopiuje RGBA8 do tekstury bez obrazu pośredniego. Gdy nic się
  nie zmieniło, pomija ponowne ładowanie poziomu do karty.
- Po pełnej kopii od początku bufora do początku poziomu 0 sterownik pamięta
  jedną parę bufor–tekstura. Dopóki ich piksele są zgodne, może pominąć
  odtworzenie 1:1 pod tymi samymi współrzędnymi i kolejną pełną kopię.
  Zapis do tekstury, zmiana piksela bufora, zapis przez swrast lub udostępnienie
  wskaźnika do piksela unieważniają tę informację. Obowiązuje założenie jednego
  wątku rysującego, jak w LRU tekstur.

Wynik na Tecrze dla okna 600×450 przy 16 bpp i limicie ustawionym na maksimum
to **21,67 FPS** na liczniku w Options → Graphics → Advanced z wybranym OpenGL.
W profilu całego przejścia przez menu 228 klatek zajęło średnio 46,55 ms
na klatkę. Spośród 69 633 prostokątów pominięto 223 odtworzenia identycznego
obrazu. Start trwał około 10 s. Logi i zrzut lokalnie w `work/tibia/`
(`closed.log`, `test5.log`, `d.bmp`). Wynik dotyczy menu, bez logowania.

Test `GLBENCH.EXE C:\TRIDTEST\GLPB.TXT w` przeszedł na Tecrze (kod 0).
Sprawdza tworzenie pbufferu, kanały i test alfa, obcinanie do wymiarów bufora,
zmianę tekstury po kopii, wyczyszczenie bufora i odczyt współdzielonej
tekstury z kontekstu okna.

## Tibia 7.6 na pulpicie, DirectDraw (21.12.2026)

Klient z `TIBIA\Tibia76\tibia76` używa DirectDraw. Na pulpicie 1024×768×16
przy limicie 201 FPS tło menu 640×480 jest zmniejszane do 600×450.
W śladzie HAL między drugą blokadą powierzchni a pierwszym Unlock mijało
około 221 ms. Zmiana okna na 640×480 usunęła obie blokady.

| Okno | Przed | Po | Próbka po |
| --- | ---: | ---: | ---: |
| 600×450 | 4,33 FPS | 40,65 FPS | 244 / 6,003 s |
| 640×480 | 66,50 FPS | 66,08 FPS | 397 / 6,008 s |

Szacunek z liczby GetBltStatus (raz na cykl menu, w śladzie 476 SetColorKey
na cykl). Zrzuty obu okien identyczne bajt po bajcie z odpowiednimi wzorcami.
Bez logowania do gry. Pliki lokalne w `work/t76` (base, s640, final, final640).

W trybie new z blt=1 `hal/newhal.c` opakowuje Blt emulacji DirectDraw
(HEL) przy CreateSurface. Do HAL pod Win16Mutex kieruje tylko nieprzycięty
SRCCOPY z WAIT między różnymi powierzchniami lokalnymi 16 bpp przy redukcji
16:15 na obu osiach do 450 tys. pikseli. Zgłoszenie BLTSTRETCH powodowało
E_NOTIMPL przy innych skalach. Pozostawienie oryginalnych możliwości
i przekazanie pozostałych operacji do HEL przywróciło m.in. 599×449.

Próbka x pochodzi z x + floor((x + 7) / 15), analogicznie y. Daje to
41 × 31 kopii 1:1 dla tła. Przy jednym kontekście D3D w oknie tego procesu
grupujemy kopie przez pole +0x284 jak w E1, przywracając je po każdej
operacji i pozostawiając ostatnią kopię ze zwykłą synchronizacją. Wersja
próbna bez grupowania dała 24,2 FPS, z globalnym e1=1 49,7 FPS. Ustawienie
E1 pozostało domyślnie wyłączone (docs/06). DDTEST 12 i 13 sprawdzają
piksele, marginesy i ścieżkę HEL z kluczem źródła. Oba bez błędów.

## DirectDraw w dowolnych proporcjach (21.12.2026)

Po v0.1.3 HAL przyspiesza powiększanie, zmniejszanie i różne kierunki
skalowania osi bez sprawdzania nazwy programu. Warunki pozostały takie
jak wyżej dla SRCCOPY w 16 bpp, bez ograniczenia do skali 16:15 i 450 tys.
pikseli. Klucze koloru, przycinanie i kopie w obrębie jednej powierzchni
pozostają w emulacji przy skalowaniu.

Dla niewielu prostokątów silnik 2D kopiuje je od razu na miejsce. Przy
większej liczbie najpierw skaluje kolumny. Przy powiększaniu wysokości
przenosi wiersze od dołu, a przy zmniejszaniu po każdym pasie dosuwa je
do góry. Obszar roboczy mieści się w prostokącie celu. DDTEST 14–25
porównuje wynik i marginesy z emulacją HEL wymuszoną przez klucz koloru,
którego nie ma we wzorze. Wszystkie próby bez różnic.

Menu Tibii 7.6, pulpit 1024×768×16, ok. 2,8 s na rozmiar, pomiar z
GetBltStatus. Osiem zrzutów identycznych z wzorcami, bez logowania.
Lokalne próbki w `work/t76` (pre, wide3).

| Okno | FPS v0.1.3 | FPS po zmianie |
| --- | ---: | ---: |
| 708×502 | 3,56 | 46,05 |
| 800×600 | 3,91 | 35,71 |
| 987×703 | 3,57 | 24,56 |
| 831×450 | 3,92 | 32,58 |
| 600×570 | 3,56 | 50,36 |
| 600×450 | 40,55 | 52,07 |
| 640×480 | 65,62 | 65,93 |
| 1012×737 | 3,55 | 23,38 |

## Tibia 7.6 w grze: kontekst D3D i kolejka (22.12.2026)

**Uruchamianie.** `tools/tecra/tibia/t76run.sh` steruje programem `T76GO.EXE`
(`tools/tecra/bench/t76go.c`) na Tecrze. Polecenie `start NAZWA` uruchamia serwer YurOTS,
jeśli nie działa, i czeka na port 7171. Potem startuje klienta, wpisuje adres
192.168.1.82 w pamięć procesu, loguje konto 111111/tibia, wybiera pierwszą postać
i robi zrzuty menu i gry. Adres trafia do czterech wpisów listy serwerów
logowania pod 0x5EFBC0, zamiast przez IP changer. Pozostałe polecenia:
- `measure NAZWA [S]`: FPS z licznika klienta (double pod 0x5F6DE8) i liczniki HAL-a,
  rozpisane przez `t76stats.py`;
- `menu NAZWA [S]`: to samo w menu, bez logowania;
- `stop`: zamyka klienta, w oknie Warning klika Exit;
- `stopserver`: zamyka klienta i serwer.

Przed zmianą pamięci program sprawdza bajty kodu klienta. Wyniki zapisuje
w `work/results/t76/`.

**Diagnoza.** W grze Tibia tworzy jeden kontekst D3D w oknie (światło, jedno
`DrawPrimitives2` na klatkę), a przy kontekście każdy Blt szedł do oryginału. W oknie
oryginał po każdym Blt zamyka listę i czeka na bezczynność układu. Na klatkę przypadało
ok. 1400 sprite'ów 32×32 z kluczem, przed każdym SetColorKey. Do tego jedno skalowanie
480×352 → 788×577, kopia 1020×717 na ekran z `IsClipped` (jeden prostokąt) i dwa Lock.

**Zmiany w `hal/newhal.c`** (okno zmaksymalizowane 1020×717, pulpit 1024×768×16):

| Krok | Gra (FPS) | Menu (FPS) |
| --- | ---: | ---: |
| HAL wyjściowy (commit 6baf89a) | 15,75 | 22,97 |
| pole +0x284 = 1 tylko na czas Blt poza ekranem | 19,62 | |
| win2d: Blt przez MMIO i kolejkę przy kontekście w oknie | 25,95 | |
| Unlock bez czekania na nasze operacje | 26,30 | |
| Blt przycinany i GetBltStatus naszym kodem | 26,41 | 30,23 |

- **win2d** (`[new] win2d=1`, domyślnie, czytane przy pierwszym kontekście). Warunki:
  dokładnie jeden kontekst D3D, w oknie i w tym procesie, grupa `queue` włączona, pierścień
  list oryginału pusty. Wtedy Blt idzie przez MMIO i kolejkę w pamięci karty jak bez D3D.
  Po każdej kopii i wypełnieniu dochodzą dwa powtórzenia 1×1, jak u oryginału przy D3D.
  Każdy callback oryginału najpierw kończy nasze operacje i wyłącza kolejkę (`orig_handoff`).
  Gdy pierścień oryginału nie jest pusty, Blt robi oryginał, który przy tym opróżnia listy.
  Pewne z kodu i testu, kolejność 2D → 3D sprawdza W2DTEST.
- **SetColorKey i Unlock** zwykłych powierzchni idą do oryginału bez czekania. Według kodu
  oryginał dotyka wtedy tylko metadanych, a układu nie (pewne). Unlock spadł z 617 µs do 0,4 µs.
- **Blt z `IsClipped`.** Oryginał nie czyta pól przycinania i rysuje `rDest`. My rysujemy
  każdy prostokąt listy w granicach `rDest` osobno, bez skalowania. Kilka prostokątów
  obsługujemy tylko z `DDBLT_WAIT` i gdy źródło nie jest celem. GetBltStatus przy win2d
  odpowiada sam, gdy pierścień oryginału jest pusty: 1,9 µs zamiast 457 µs.

**Odrzucone: powtórzenia 1×1 tylko przy oddaniu układu oryginałowi.** W2DTEST przeszedł bez
różnic, ale Tecra zawiesiła się całkowicie przy starcie Tibii i wymagała twardego restartu.
Prawdopodobna przyczyna: GDI rysuje przez `.drv` bez oddania układu przez HAL, a `.drv`
czeka na wzorzec bezczynności 0x2800, który bez powtórzeń może nie nadejść (do sprawdzenia,
wymaga zawieszeń). Powtórzenia zostają po każdej operacji.

**Klatka po zmianach** (38 ms, zapis zdarzeń `TRIDEV_T_BLT`, `tecractl.py trace`):

| Etap | Czas |
| --- | ---: |
| skalowanie 480×352 → 788×577, ok. 535 kopii 2D | 13,7 ms |
| kopia na ekran 1020×717 | ok. 4,8 ms |
| ok. 1400 sprite'ów, układ ok. 8,4 µs na kopię 32×32 (`ENGTEST` q) | ok. 11,8 ms |
| `DrawPrimitives2` (światło) | 2,35 ms |

Układ pracuje więc ok. 32,6 ms z 38 ms klatki. Kopia na ekran przestała czekać, ale czekanie
przeszło na limit kolejki. `g_q_cost` zerowało się wtedy dopiero przy bezczynności, więc co
ok. 10 ms pracy układu procesor czekał na pełne opróżnienie. Rejestr postępu kolejki znalazł
później `ENGTEST` p (0x2F00 czytany w trakcie pracy, następna sekcja).

**Następny krok: skalowanie silnikiem 3D (do zbadania).** Najdroższe w skalowaniu są wąskie
kolumny: ok. 309 kopii po 2–3 piksele szerokości na 352 wiersze. Gniazda tekstur mają własny
pitch (0x2D80–0x2D94, `docs/08`). Powierzchnia gry (pitch 960) może więc być teksturą
512×512 bez kopiowania. Skalowanie byłoby wtedy jednym prostokątem z próbkowaniem
najbliższym. Tibia dalej woła zwykły Blt DirectDraw, a silnik 3D działa tylko wewnątrz
callbacku. Otwarte pytania:
- czy oryginał przy kontekście w oknie wysyła cały swój stan przy następnym
  `DrawPrimitives2` (według kodu tak, gdy pole +0x284 = 0: `docs/06`, E1; do sprawdzenia
  na sprzęcie);
- jak oddzielić pracę 2D i 3D (oryginał robi to powtórzeniami 1×1);
- zgodność próbkowania z HEL.

**Test.** `W2DTEST.EXE wynik [klatki]` odtwarza wzorzec Tibii: kontekst D3D na powierzchni
480×352, sprite'y z kluczem, sceny D3D w środku serii, skalowanie i kopię do okna częściowo
zasłoniętego małym oknem (4 prostokąty przycinania). Porównuje grę, skalowanie i okno
z obrazem liczonym na CPU oraz sprawdza, że zasłona się nie zmieniła. Na końcowym HAL-u
0 różnic w 6 klatkach.

## Tibia 7.6: kolejka, model kosztu i granica skalowania 2D (22.12.2026, cd.)

Okno zmaksymalizowane 1020×717, 16 bpp. Liczby FPS z różnych miejsc mapy nie są porównywalne:
na tym samym HAL-u dwa miejsca dały 34,1 i 30,6 FPS. Dlatego wersje porównano w jednym
miejscu (tabela niżej), przełącznikami w HAL.INI, z restartem samego klienta.

**Postęp kolejki** (`ENGTEST` p, pewne dla testu). 0x2F00 czytany w trakcie pracy podaje
zapełnienie kolejki w jednostkach 16 B. Przy wypełnieniu z siedmioma zapisami spada o ok.
3,5, przy bezczynności wynosi 0. Rejestry 0x2158 i 0x2138 oddają wartości bieżącej operacji.
Układ pobiera z wyprzedzeniem ok. 24 zapisy. Odczyty w trakcie pracy niczego nie psuły.
`q_room` czeka więc tylko, aż w kolejce zostanie najwyżej limit minus koszt nowej operacji,
a nie na pełną bezczynność. Pracę, która jeszcze czeka, liczy z historii operacji
i zapełnienia (`q_remaining`). W pierwszym miejscu (przed świątynią) dało to 26,41 → 27,81 FPS,
a układ był zajęty 70,6% czasu zamiast 63,5% (`GPUBUSY`).

**Czekanie przed kopią na ekran** (zdarzenie `QSTAT`, pewne). Zaraz po skalowaniu kolejka ma
26 KB, czyli ok. 9,2 ms szacowanej pracy. Po GetBltStatus jest 7,9 ms przerwy bez żadnego
wywołania HAL-a. Na wejściu do Blt z `IsClipped` kolejka jest już pusta, a 0x2800 = 0x84AA8AFF,
czyli wzorzec bezczynności z `.drv`. Przed każdym Blt na ekran coś poza HAL-em czeka więc na
cały układ. Prawdopodobnie DirectDraw woła `deBeginAccess` w `.drv` (1008:8A1A, `docs/03`),
a ten czeka na bezczynność. Położenie kursora nie ma znaczenia: kursor w oknie dał 27,87 FPS,
poza oknem 27,56. Skutek: cała praca układu przed kopią na ekran, w tym całe skalowanie,
leży na ścieżce krytycznej klatki. Klatka to ok. 16–19 ms pracy procesora do
`DrawPrimitives2`, potem `DrawPrimitives2` (2,6 ms, oryginał), potem skalowanie
(ok. 13,5 ms układu) i ok. 100 sprite'ów.

**Model kosztu kolejki** (`op_cost`, pewne z pomiarów). Stary model liczył 2600 jednostek
(ok. 6 µs) na operację, a przy D3D drugie tyle, bez kosztu wiersza. Sprite 32×32 wychodził
w nim ok. 19 µs, a układ potrzebuje ok. 8–10 µs. Kolumna 2×352 wychodziła 11–17 µs przy
rzeczywistych 30 µs. Limit 4 M zatrzymywał przez to procesor przy sprite'ach ok. 3 ms na
klatkę, zanim układ dostał pracę. Nowy model:

| Składnik | Jednostki | Czas |
| --- | ---: | ---: |
| kopia, na piksel | 3 | |
| wiersz | 30 | ok. 70 ns |
| operacja | 600 | ok. 1,4 µs |
| powtórzenie 1×1 przy D3D | 450 | ok. 1 µs |

Wynik modelu sprawdzony na SCLTEST: kolumna 2×352 32,6 µs (zmierzone 30,5), kopia
1020×717 5,1 ms (4,8), blok 64×11 7,0 µs (5,3). Limit to 6 M, czyli ok. 14 ms pracy
układu. Najmniejszy koszt operacji to limit / 1250, więc w pierścieniu 256 KB nie ma nigdy
więcej niż ok. 130 KB zapisów. Pierścień rezerwuje `.drv`, nowej pamięci nie zajmujemy.
HAL.INI `[new]`, czytane przy DriverInit i przy pierwszym kontekście D3D:
- `qmax=` limit w tysiącach jednostek, domyślnie 6000;
- `qold=1` stary model, do porównań; jego limit jest ograniczony do 6000.

**Stan kolejki bez odczytu 0x2C04.** `q_on()` czytał rejestr przy każdym Blt. Teraz HAL
pamięta stan i zapomina go:
- przy każdym oddaniu układu oryginałowi albo ICD;
- po wyłączeniu kolejki;
- przy DriverInit;
- najpóźniej po 4 ms.

Sprite w HAL-u: mediana 2,32 → 2,10 µs. Odczyt rejestru kosztuje więc ok. 0,2 µs, nie
0,8 µs jak odczyt pamięci karty. Zysk ok. 0,3 ms na klatkę.

**Porównanie w jednym miejscu** (15 s, kursor w oknie):

| Ustawienie | FPS | Blt śr. |
| --- | ---: | ---: |
| `qold=1 qmax=4000` (jak przed tymi zmianami) | 28,26 | 8,7 µs |
| `qold=0 qmax=4000` | 29,50 | 7,4 µs |
| `qold=1 qmax=6000` | 30,03 | 2,9 µs |
| `qold=0 qmax=6000` (domyślnie) | 30,92 | 2,9 µs |
| `qold=0 qmax=8000` | 31,02 | 2,2 µs |
| `qold=0 qmax=12000` | 31,07 | 2,2 µs |

Powyżej 6000 przyrost mieści się w szumie, a dłuższa kolejka wydłuża najgorsze czekanie Locka
i GDI. Dlatego domyślnie zostaje 6000. Kontrola na końcowym HAL-u, wszędzie 0 złych pikseli:
- W2DTEST: 6 klatek, 0 różnic;
- DDTEST: wszystkie testy;
- GDISTRES z D3DBENCH w oknie (`ws`, 38 s, 95 tys. pikseli GDI);
- GDISTRES z FLIPTEST.

**Granica skalowania silnikiem 2D** (SCLTEST, ENGTEST s; pewne dla pomiarów). Dane:
- Skalowanie 480×352 → 788×577 bez D3D trwa 13,3 ms: oś X 10,0 ms, oś Y 3,2 ms. Z kontekstem
  D3D trwa 13,65 ms, bo dochodzą powtórzenia 1×1.
- Kolumny 1, 2, 3 i 8 pikseli na 352 wiersze: 29,0, 30,0, 33,6 i 44,7 µs. Kopia 788×577:
  3,04 ms (6,7 ns na piksel).
- Wąska kopia 2×128 kosztuje 73–87 ns na wiersz przy pitchu 64–512 B, 107 ns przy 1024 B
  i 147 ns przy 2048 B.
- Każda kopia 2D ma jedno przesunięcie źródła względem celu. Oś X 480 → 788 ma 309 różnych
  przesunięć, więc potrzeba ok. 309 × 352 ≈ 109 tys. wierszy operacji, po co najmniej
  ok. 70 ns każdy. To minimum ok. 7,6 ms. Oś Y to ok. 3 ms przepisywania pikseli.

Sprawdzony i odrzucony układ okresowy (788/480 = 197/120). Źródło widziane ze skokiem
240 B, bufor pośredni ze skokiem 400 B:
- Kolumna 2×352 trwa 27,6 µs zamiast 30,0 µs.
- Oś Y potrzebowałaby jednak 4 razy więcej operacji (904 zamiast 226).
- Bilans to około zera, a do tego stały bufor ok. 560 KB.

`STRETCHDIBITS` w `.drv` skaluje procesorem. Sprzętowej komendy skalowania 2D nie ma
(sekcja „Sprzętowe skalowanie w silniku 2D” niżej). Skalowanie przez silnik 2D (13,3 ms) jest blisko granicy układu. Wyraźnie skrócić
może je tylko teksturowany prostokąt w silniku 3D wewnątrz Blt DirectDraw, szacunkowo
3–5 ms (do zbadania, poprzednia sekcja).

**Narzędzia.**
- `SCLTEST.EXE wynik [d]`: koszt skalowania i jego części przez Blt DirectDraw, bez D3D
  i z kontekstem.
- `GPUBUSY.EXE wynik [s]`: zajętość układu, transfer list i zapełnienie kolejki, próbki co
  1 ms.
- `ENGTEST` s: wąskie kopie a pitch.
- `ENGTEST` p: odczyty 0x2F00–0x2F3C, 0x2138 i 0x2158 w trakcie pracy kolejki.
- `T76GO` krok `mouse X Y` (kursor w punkt ekranu), położenie kursora w wyniku kroku `fps`.
- `t76run.sh`: zmienna `T76PRE` z krokami przed pomiarem.
- Zdarzenie `TRIDEV_T_QSTAT` (typ 9: stan kolejki po GetBltStatus, przed Blt przycinanym
  i po skalowaniu; `tecractl.py trace`).

## Sprzętowe skalowanie w silniku 2D: nie ma go (22.12.2026)

Szukałem komendy skalowania w silniku 2D, bo skalowanie Tibii przez kopie 2D trwa 13,3 ms.
Wynik: silnik 2D XP nie umie skalować (pewne co do kodów operacji, prawdopodobne co do
całego układu 2D).

**Kod sterowników.** Sprawdzone zapisy do 0x2100–0x21FF w HAL-u i `.drv` Toshiby 6046,
HAL-u, `.drv` i ICD Tridenta 6077 oraz HAL-u XP4 (pewne):
- Kody operacji (bajt 0 rejestru 0x2124) to tylko 1 (kopia), 2 (wypełnienie), 3 (odcinek
  poziomy, długość w 0x2142) i 4 (linia Bresenhama, wzór w 0x2144).
- Rozmiar jest zawsze jeden (0x2140). Żaden sterownik nie zgłasza ani nie robi skalowania
  w 2D. `STRETCHBLT` i `STRETCHDIBITS` w `.drv` skalują procesorem.
- `.drv` ma za to sprzętowe przycinanie: 0x2148 i 0x214C to rogi prostokąta (X<<16 | Y,
  prawy dolny włącznie), a włącza je bit 30 rejestru 0x2128 (z kodu `BITBLT`, poza
  prostokątem nie sprawdzone).

**Źródła publiczne.**
- X.org (`trident_regs.h`, `xp_accel.c`): kody TGUI 0–9, czyli kopia, kopia ROP4, odcinek,
  linia, krótki wektor, szybka linia, trapez i elipsy. Skalowania nie ma. XP używa tam tylko
  kopii i linii.
- Datasheet CyberBlade i1 (VT8601A): silnik 2D robi BitBLT, przesył obrazu i tekstu, linie,
  krótkie wektory, wypełnienia i przycinanie. Skaluje tylko wideo: nakładka przy wyświetlaniu
  (CR80–CR83) i zmniejszanie przy przechwytywaniu. Żadne nie zapisuje powiększonego obrazu do
  pamięci.
- VBIOS 1.60 nie używa silnika 2D. Ma tylko skalowanie panelu przy wyświetlaniu (GR52/GR53).

**Próby na Tecrze** (`OPPROBE.EXE`, wyniki w `work/results/t76/opprobe-*.txt`):
- Zbiór rejestrów silnika 2D to 16 słów 0x2120–0x215F. Reszta 0x2100–0x21FF to ich lustra
  (odczyt `MMIOSCAN`). Nie ma więc miejsca na osobny rozmiar źródła.
- Wszystkie 256 wartości bajtu operacji przy kopii z przycinaniem: dekoder zna tylko pięć
  operacji. Bity 0–2 równe 0 dają brak operacji, 2 kopię ROP4, 3 odcinek, 4 linię (te trzy
  tylko przy zgaszonym bicie 3). Każda inna wartość działa jak zwykła kopia. Żadna nie
  zawiesiła układu.
- Bity 3, 4, 7, 11, 17–21, 23, 24, 28 i 29 rejestru 0x2128 oraz bity 18–23 słowa komendy nie
  zmieniają kopii. Przy bicie 27 albo 31 rejestru 0x2128 w celu nic się nie pojawia (dokąd idą
  piksele, do sprawdzenia; może inna pamięć).

**Wniosek.** Jedynym blokiem układu, który powiększa obraz w pamięci, jest silnik 3D
(teksturowanie). Szybsze skalowanie da więc tylko teksturowany prostokąt rysowany przez HAL
wewnątrz zwykłego Blt DirectDraw. Tibia dalej używa DirectDraw.

## Skalowanie silnikiem 3D wewnątrz Blt (`scale3d`, 22.12.2026)

Tibia dalej woła zwykły Blt DirectDraw. Przy `[new] scale3d=1` HAL rysuje skalowanie bez
klucza jednym teksturowanym trójkątem silnika 3D zamiast setek kopii 2D. Opcja jest domyślnie
wyłączona (pole „3D engine stretch” w zakładce „3D Driver”, `docs/29`). HAL czyta ją przy
DriverInit i przy pierwszym kontekście D3D, jak `qmax`, więc zmiana działa od następnego
uruchomienia gry bez restartu Windows.

**Jak to działa** (`scale3d()` w `hal/newhal.c`, rejestry z `docs/08`):
- Tekstura to sama powierzchnia źródła: gniazdo 0 z jej adresem i pitchem, bez kopiowania.
  Rozmiar tekstury to najbliższa potęga dwójki ≥ prawej i dolnej krawędzi źródła (do 2048).
  Próbkowanie najbliższe, kolor i alfa z tekstury, bez Z, mieszania, mgły i ditheringu.
- Środki pikseli celu leżą w liczbach całkowitych, jak w D3D. Próba z przesunięciem o 0,5
  dała źle połowę obrazu (pewne, `TEXSCALE` wariant d).
- Współrzędne tekstury dają te same próbki co HEL i nasza ścieżka 2D:
  `próbka = (p·src + bias) / dst`. Do U i V dochodzi przesunięcie w środku przedziału, który
  zachowuje wszystkie próbki: `(dst − rmax − rmin) / 2`, gdzie rmin i rmax to skrajne reszty
  `(p·src + bias) mod dst`.
- Zwykły prostokąt z dwóch trójkątów dawał złe dwie kolumny Tibii (98 i 295 przy 480 → 788),
  tylko w trójkącie, którego lewa krawędź jest przekątną. Układ liczy u na początku wiersza
  wzdłuż lewej krawędzi i przy ukośnej myli się o ok. 2–4/788 teksela. Rozwiązanie: jeden
  trójkąt (xa, ya), (xa+2w, ya), (xa, ya+2h) z pionową lewą i poziomą górną krawędzią,
  obcięty do prostokąta celu nożyczkami układu (0x2C80/0x2C84). Obraz zgadza się wtedy co do
  piksela (pewne dla rozmiarów z tych prób).
- Przed rysowaniem: kolejka pusta, listy i oba silniki bezczynne. Rysujemy synchronicznie:
  po trójkącie czekamy na bezczynność (0x2800 bity 31 i 0). 0x2C00 i 0x2C04 (z bitem kolejki)
  dają się odczytać i wracają do poprzednich wartości. Pozostałe rejestry 3D są tylko do
  zapisu. Odtworzenie ich zostawiamy kontekstowi D3D w oknie (pole +0x284 = 0): oryginał przy
  BeginScene i `DrawPrimitives2` wysyła wtedy cały stan od nowa. Potwierdza to W2DTEST:
  czworokąty D3D rysowane po skalowaniu są poprawne.
- Ścieżka działa tylko bez kontekstu D3D albo przy jednym kontekście w oknie bieżącego
  procesu (win2d), bez otwartego kontekstu ICD (ICD swojego stanu nie odtwarza), w 16 bpp
  RGB565 i dla powierzchni poza łańcuchem Flip. Pozostałe przypadki idą jak dotąd przez 2D.

**Pomiar w `TEXSCALE.EXE`** (`tools/tecra/bench/texscale.c`, wyniki w `work/results/t76/texscale-*.txt`;
480×352 → 788×577, porównanie z obrazem HEL liczonym na CPU):

| Wariant | Czas | Złe piksele |
| --- | ---: | ---: |
| prostokąt z dwóch trójkątów, przesunięcie w środku | 2,61–2,67 ms | 1154 (kolumny 98, 295) |
| jeden trójkąt z nożyczkami, przesunięcie w środku | 2,57–2,67 ms | 0 |
| jeden trójkąt, tylko X (788×352) | 1,63 ms | 0 |
| skalowanie 2D (dla porównania, SCLTEST) | 13,3–13,65 ms | 0 |

Układ wypełnia ok. 171 Mpix/s.

**Wyniki** (Tecra, 16 bpp, HAL z `scale3d`):
- W2DTEST (wzorzec Tibii z kontrolą obrazu): klatka 61,3 → 49,5 ms, 0 różnic w grze,
  skalowaniu i oknie, także w 356 klatkach pod GDISTRES.
- DDTEST: 19 rozmiarów skalowania (powiększanie, zmniejszanie, rozmiar 1, z kluczem i bez)
  zgodnych z HEL co do piksela. Przypadki bez klucza w obu osiach 0,7–1,8 ms → 0,19–0,37 ms.
  Skalowanie tylko w jednej osi bez zysku (np. 175×111 → 175×220 323 → 336 µs), z kluczem bez
  zmian (ścieżka 3D się nie włącza).
- Tibia 7.6 w grze, okno zmaksymalizowane, ta sama pozycja postaci, 15 s:

| `scale3d` | FPS średnio | min–maks |
| --- | ---: | --- |
| 0 | 30,76 | 30,24–30,91 |
| 1 | 47,87 | 46,97–48,23 |

**GDI przy teście.** Użytkownik zauważył, że okno GDISTRES odświeża się wolniej przy
W2DTEST. GDISTRES z W2DTEST na 40 klatek, na przemian: przy `scale3d=0` 66,8 i 66,2
operacji GDI na sekundę, przy `scale3d=1` 60,2 i 63,8 (pierwsze, dłuższe porównanie: 84 i 65).
Przyczyna do sprawdzenia. Synchroniczne czekanie na trójkąt (ok. 2,7 ms na klatkę W2DTEST
z ok. 660 ms) tego nie tłumaczy. `.drv` czeka na bezczynność całego układu bez limitu czasu
(1000:4B9B), więc trwała zmiana stanu 0x2800 zawiesiłaby GDI. Tak się nie dzieje.

**Wyciek kontekstów po zabitym procesie (poprawione).** Proces zabity albo zawieszony
(TerminateProcess, np. przez GDISTRES po limicie czasu) nie woła ContextDestroy. Win98 sprząta
po nim callbackiem DestroyDDLocal; oryginał zwalnia w nim tylko tablicę uchwytów powierzchni,
a kontekstów nie niszczy (docs/09, „Quake 3 za ciemny”). Nasz licznik
`g_contexts` zostawał za duży aż do restartu Windows. Każdy następny D3D w oknie, także
Tibia, szedł wtedy przez oryginał bez win2d i bez `scale3d` (W2DTEST 106 ms na klatkę zamiast
50–56 ms). Teraz HAL zapamiętuje obiekt DirectDraw (`lpDDLcl`) każdego kontekstu i przy
DestroyDDLocal tego obiektu zdejmuje jego niezniszczone konteksty z licznika. Gdy to były
ostatnie, przy pustym pierścieniu list oryginał wraca na MMIO, jak po ContextDestroy.
Sprawdzone: W2DTEST zabity po 20 s (7 utworzonych kontekstów, 6 zniszczonych), następne
uruchomienie 50–52 ms na klatkę.
